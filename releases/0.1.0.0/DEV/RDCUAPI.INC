; SPDX-License-Identifier: MPL-2.0
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
; This Source Code Form is subject to the terms of the Mozilla Public
; License, v. 2.0. If a copy of the MPL was not distributed with this file,
; You can obtain one at https://mozilla.org/MPL/2.0/.

; The programmer's guide: docs/using/GUIDE.TXT, INTEGR.TXT and API.TXT
; in the source, GUIDE.TXT, INTEGR.TXT and API.TXT in the download's DEV folder.

; rdcuapi.inc - the DOS driver's programming interface on INT 2Fh, for NASM: the
; codes, the errors, the request block's and the public block's offsets and the
; offsets of the structures answered.
;
; Written new in rdc-usb-dos (design record 0007, sections 11 and 12; design record
; 0011, question 177).
; src/include/rdcuapi.h is the same list for C, where each value is explained;
; scripts/check-api.py, run by both builds, stops the build where a name of one is
; missing from the other or their values differ.

; Guide: Versions: INTEGR.TXT, "Versions"
RDCU_API_MAJOR          equ 0
; every name below is defined whatever a caller defines; RDCU_API_V09=0 is the
; driver build's own switch for its 0.8 comparison image and lowers the version
; alone. Where it is not given it is 0 for the driver's own sources, and the
; version is the interface's
%assign RDCU_API_OLD 0
%ifdef RDCU_API_V09
%if RDCU_API_V09 == 0
%assign RDCU_API_OLD 1
%endif
%else
%define RDCU_API_V09 0
%endif
%if RDCU_API_OLD
RDCU_API_MINOR          equ 8
RDCU_API_VERSION        equ 0008h
%else
RDCU_API_MINOR          equ 13
RDCU_API_VERSION        equ 000Dh
%endif

; Guide: Serial exchange: API.TXT, "Serial exchange"
; Interface 0.12: serial exchange and staging spans (design record 0016, sections 14.4 and 14.5).
RDCU_API_VERSION_12                          equ 12
RDCU_FN_SER_XFER                             equ 00083h
RDCU_AL_SER_STAGE                            equ 4

RDCU_SERXFER_TOKEN                           equ 0
RDCU_SERXFER_BAUD                            equ 4
RDCU_SERXFER_DATA_BITS                       equ 8
RDCU_SERXFER_PARITY                          equ 9
RDCU_SERXFER_STOP_CODE                       equ 10
RDCU_SERXFER_PARITY_CHECK                    equ 11
RDCU_SERXFER_SETTINGS_COUNT                  equ 12
RDCU_SERXFER_FLOW                            equ 14
RDCU_SERXFER_XON                             equ 16
RDCU_SERXFER_XOFF                            equ 17
RDCU_SERXFER_XON_LIM                         equ 18
RDCU_SERXFER_XOFF_LIM                        equ 20
RDCU_SERXFER_ROOT_PSP                        equ 22
RDCU_SERXFER_TX_OFF                          equ 24
RDCU_SERXFER_TX_SEG                          equ 26
RDCU_SERXFER_TX_COUNT                        equ 28
RDCU_SERXFER_RX_OFF                          equ 30
RDCU_SERXFER_RX_SEG                          equ 32
RDCU_SERXFER_RX_ROOM                         equ 34
RDCU_SERXFER_ACK_OVERRUN                     equ 36
RDCU_SERXFER_ACK_PARITY                      equ 37
RDCU_SERXFER_ACK_FRAMING                     equ 38
RDCU_SERXFER_ACK_BREAK                       equ 39
RDCU_SERXFER_FLAGS                           equ 40
RDCU_SERXFER_USER_RX_CAPACITY                equ 42
RDCU_SERXFER_USER_RX_FREE                    equ 44
RDCU_SERXFER_ACK_CTS                         equ 46
RDCU_SERXFER_ACK_DSR                         equ 47
RDCU_SERXFER_ACK_RI_END                      equ 48
RDCU_SERXFER_ACK_DCD                         equ 49
RDCU_SERXFER_MANUAL                          equ 50
RDCU_SERXFER_INPUT_RSV                       equ 51
RDCU_SERXFER_OUT_TOKEN                       equ 52
RDCU_SERXFER_PRESENT                         equ 56
RDCU_SERXFER_GENERATION                      equ 57
RDCU_SERXFER_LIFECYCLE                       equ 58
RDCU_SERXFER_MODEM                           equ 59
RDCU_SERXFER_LINE_EVENTS                     equ 60
RDCU_SERXFER_MODEM_DELTAS                    equ 61
RDCU_SERXFER_OVERRUN                         equ 62
RDCU_SERXFER_PARITY_EVENT                    equ 63
RDCU_SERXFER_FRAMING                         equ 64
RDCU_SERXFER_BREAK_EVENT                     equ 65
RDCU_SERXFER_CTS                             equ 66
RDCU_SERXFER_DSR                             equ 67
RDCU_SERXFER_RI_END                          equ 68
RDCU_SERXFER_DCD                             equ 69
RDCU_SERXFER_TX_TAKEN                        equ 70
RDCU_SERXFER_RX_RETURNED                     equ 72
RDCU_SERXFER_TX_CORE                         equ 74
RDCU_SERXFER_TX_INFLIGHT                     equ 76
RDCU_SERXFER_TX_RING                         equ 78
RDCU_SERXFER_WORK                            equ 80
RDCU_SERXFER_FLOW_STATE                      equ 81
RDCU_SERXFER_GATES                           equ 82
RDCU_SERXFER_OUT_RSV                         equ 83
RDCU_SERXFER_SETTINGS_PUBLISHED              equ 84
RDCU_SERXFER_SETTINGS_APPLIED                equ 86
RDCU_SERXFER_TX_PURGE_PUBLISHED              equ 88
RDCU_SERXFER_RX_PURGE_PUBLISHED              equ 89
RDCU_SERXFER_TX_PURGE_APPLIED                equ 90
RDCU_SERXFER_RX_PURGE_APPLIED                equ 91
RDCU_SERXFER_TAIL_RSV                        equ 92
RDCU_SERXFER_BYTES                           equ 96
RDCU_SERXFER_SLOTS                           equ 4

RDCU_SERXFER_OP_TRANSFER                     equ 0
RDCU_SERXFER_OP_TAKE                         equ 1
RDCU_SERXFER_OP_RELEASE                      equ 2
RDCU_SERXFER_OP_STATUS                       equ 3
RDCU_SERXFER_OP_LEASE                        equ 4

RDCU_SERXFER_LEASE_HOLD                      equ 0
RDCU_SERXFER_LEASE_RENEW                     equ 1

RDCU_SERXFER_F_RING_ONLY                     equ 1
RDCU_SERXFER_F_SETTINGS                      equ 2
RDCU_SERXFER_F_PURGE_TX                      equ 4
RDCU_SERXFER_F_PURGE_RX                      equ 8
RDCU_SERXFER_F_DTR                           equ 16
RDCU_SERXFER_F_RTS                           equ 32
RDCU_SERXFER_F_BREAK                         equ 64
RDCU_SERXFER_F_RETAKE                        equ 128
RDCU_SERXFER_F_REPLAY                        equ 256
RDCU_SERXFER_F_KNOWN                         equ 511

RDCU_SERXFER_MANUAL_NONE                     equ 0
RDCU_SERXFER_MANUAL_SETXOFF                  equ 1
RDCU_SERXFER_MANUAL_SETXON                   equ 2
RDCU_SERXFER_MANUAL_SETRTS                   equ 3
RDCU_SERXFER_MANUAL_CLRRTS                   equ 4
RDCU_SERXFER_MANUAL_SETDTR                   equ 5
RDCU_SERXFER_MANUAL_CLRDTR                   equ 6

RDCU_SERXFER_LIFE_AWAY                       equ 0
RDCU_SERXFER_LIFE_ABSENT                     equ 1
RDCU_SERXFER_LIFE_PRESENT                    equ 2

RDCU_SERXFER_WORK_RAN                        equ 1
RDCU_SERXFER_WORK_OWED                       equ 2
RDCU_SERXFER_WORK_STAGED                     equ 4
RDCU_SERXFER_WORK_READY                      equ 8
RDCU_SERXFER_WORK_MISMATCH                   equ 32

RDCU_SERXFER_FLOW_REMOTE_HOLD                equ 1
RDCU_SERXFER_FLOW_XOFF_SENT                  equ 2
RDCU_SERXFER_FLOW_TX_HALTED                  equ 4
RDCU_SERXFER_FLOW_BRIDGE_IDLE                equ 8
RDCU_SERXFER_FLOW_MANUAL_HOLD                equ 16

RDCU_SERXFER_GATE_TX_PURGED                  equ 1
RDCU_SERXFER_GATE_RX_PURGED                  equ 2
RDCU_SERXFER_GATE_INITIAL_RELEASED           equ 4
RDCU_SERXFER_GATE_SETTINGS_FAILED            equ 8

RDCU_SERXFER_LINE_OVERRUN                    equ 1
RDCU_SERXFER_LINE_PARITY                     equ 2
RDCU_SERXFER_LINE_FRAMING                    equ 4
RDCU_SERXFER_LINE_BREAK                      equ 8
RDCU_SERXFER_LINE_ATTRIBUTED                 equ 128

RDCU_SERXFER_MODEM_CTS                       equ 1
RDCU_SERXFER_MODEM_DSR                       equ 2
RDCU_SERXFER_MODEM_RI_END                    equ 4
RDCU_SERXFER_MODEM_DCD                       equ 8

RDCU_SERXFER_STAGE_REQ                       equ 00000h
RDCU_SERXFER_STAGE_RESULT                    equ 00020h
RDCU_SERXFER_STAGE_TX                        equ 000A0h
RDCU_SERXFER_STAGE_RX                        equ 004A0h
RDCU_SERXFER_STAGE_END                       equ 00CA0h
RDCU_SERXFER_STAGE_BYTES                     equ 01000h

; Guide: Pointer sources: API.TXT, "Pointer sources"
; Interface 0.11 assigns 0090h-0092h to shell pointer requests (record 0049,
; sections 2 and 3). The 0.10 serial range remains 0080h-0081h (record 0047).
; Interface 0.13 serves the sound calls 0050h-0054h and 0058h on the DOS image
; (record 0035, section 2).
RDCU_API_VERSION_11              equ 11
RDCU_FN_PTR_REGISTER             equ 0x90
RDCU_FN_PTR_WITHDRAW             equ 0x91
RDCU_FN_PTR_MAILBOX              equ 0x92
RDCU_PTR_MARKER                  equ 0x5054

RDCU_PTR_ID_NONE                 equ 0
RDCU_PTR_ID_USB                  equ 1
RDCU_PTR_ID_WINHID               equ 2
RDCU_PTR_ID_BIOS                 equ 3

RDCU_PTR_F_AUX                   equ 1
RDCU_PTR_F_ROUTE                 equ 2
RDCU_PTR_F_DISJOINT              equ 4
RDCU_PTR_F_KNOWN                 equ 7

RDCU_PTR_PROTO                   equ 1
RDCU_PTR_NAME_BYTES              equ 16
RDCU_PTR_REPORT_BYTES            equ 16
RDCU_PTR_REPORT_DX               equ 0
RDCU_PTR_REPORT_DY               equ 2
RDCU_PTR_REPORT_ABSX             equ 4
RDCU_PTR_REPORT_ABSY             equ 6
RDCU_PTR_REPORT_WHEEL            equ 8
RDCU_PTR_REPORT_BUTTONS          equ 9
RDCU_PTR_REPORT_ID               equ 10
RDCU_PTR_REPORT_FLAGS            equ 11
RDCU_PTR_REPORT_SEQ              equ 12

RDCU_PTR_REPORT_F_ABS            equ 1
RDCU_PTR_REPORT_F_OVERRUN        equ 2
RDCU_PTR_BTN_LEFT                equ 1
RDCU_PTR_BTN_RIGHT               equ 2
RDCU_PTR_BTN_MIDDLE              equ 4
RDCU_PTR_BTN_BACK                equ 8
RDCU_PTR_BTN_FORWARD             equ 16

RDCU_PTR_OP_PUT                  equ 0
RDCU_PTR_OP_RENEW                equ 1
RDCU_PTR_OP_READ                 equ 2
RDCU_PTR_OP_CLOSE                equ 3
RDCU_PTR_OP_START                equ 4
RDCU_PTR_OP_ACKDIS               equ 5

RDCU_PTR_LEASE_TICKS             equ 36
RDCU_PTR_RENEW_TICKS             equ 9
RDCU_PTR_CLAIM_TICKS             equ 9
RDCU_PTR_TICK_WRAP               equ 0x1800B0
RDCU_PTR_CALL_BYTES              equ 52
RDCU_API_VERSION_09                     equ 09h

; Guide: Serial ports: API.TXT, "Serial ports"
; Serial port view (record 0047).
RDCU_API_VERSION_10                 equ 10
RDCU_FN_SER_PORTS                   equ 128
RDCU_FN_SER_RATE                    equ 129
RDCU_SER_RESERVED_KICK              equ 130
RDCU_SERPORT_BYTES                  equ 32
RDCU_SERPORT_INDEX                  equ 0
RDCU_SERPORT_COM                    equ 1
RDCU_SERPORT_STATE                  equ 2
RDCU_SERPORT_KIND                   equ 3
RDCU_SERPORT_ID                     equ 4
RDCU_SERPORT_VID                    equ 6
RDCU_SERPORT_PID                    equ 8
RDCU_SERPORT_RESERVED               equ 10
RDCU_SERPORT_RATE                   equ 12
RDCU_SERPORT_SEGMENT                equ 16
RDCU_SERPORT_OFFSET                 equ 18
RDCU_SERPORT_NAME                   equ 20
RDCU_SER_STATE_PRESENT              equ 1
RDCU_SER_STATE_OPEN                 equ 2
RDCU_SER_STATE_FOSSIL               equ 4
RDCU_SER_KIND_UNKNOWN               equ 0
RDCU_SER_KIND_ACM                   equ 1
RDCU_SER_KIND_FTDI                  equ 2
RDCU_SER_KIND_PL2303                equ 3
RDCU_SER_KIND_CP210X                equ 4
RDCU_SER_KIND_CH34X                 equ 5

; Guide: Finding the driver: API.TXT, "Finding the driver"
RDCU_MX_FIRST           equ 0C0h
RDCU_MX_BX              equ 4452h       ; 'RD'
RDCU_MX_CX              equ 5543h       ; 'CU'
RDCU_WAPI_CX            equ 4157h       ; 'WA': RDCUWAPI.COM's answer on D4h

RDCU_PB_SIG             equ 0
RDCU_PB_VERSION         equ 4
RDCU_PB_SIZE            equ 6
RDCU_PB_ID              equ 8
RDCU_PB_STATE           equ 9
RDCU_PB_MOUSE           equ 10
RDCU_PB_MLAYOUT         equ 12
RDCU_PB_SEG             equ 14
RDCU_PB_RSV             equ 16
RDCU_PB_BYTES           equ 20
RDCU_MB_LAYOUT          equ 0001h

RDCU_ST_SERVING         equ 0
RDCU_ST_WINDOWS         equ 1
RDCU_ST_ASIDE           equ 2
RDCU_ST_NOHC            equ 3

RDCU_AL_CHECK           equ 00h
RDCU_AL_CALL            equ 01h
RDCU_AL_MOUSE           equ 03h
; internal: begin (between this repository's own drivers; not part of the interface)
RDCU_AL_BOOT            equ 05h                 ; the link to the Windows 9x boot VxD (record 0051, section 6)
; internal: end

; Guide: Function codes, each described in API.TXT
RDCU_FN_INFO            equ 0001h
RDCU_FN_USBTREE         equ 0010h
RDCU_FN_USBDESC         equ 0011h
RDCU_FN_USBEJECT        equ 0012h
RDCU_FN_TBTREE          equ 0013h
RDCU_FN_HCS             equ 0014h
RDCU_FN_INPUT           equ 0015h
RDCU_FN_DISKS           equ 0020h
RDCU_FN_RAWREAD         equ 0021h
RDCU_FN_UNITS           equ 0022h
RDCU_FN_CDREQ           equ 0023h
RDCU_FN_BIOSMAP         equ 0025h
RDCU_FN_LOG             equ 0030h
RDCU_FN_SETOPT          equ 0040h
RDCU_FN_FLUSH           equ 0041h
RDCU_FN_LOGX            equ 0042h
RDCU_LOGX_NEWEST        equ 0
RDCU_LOGX_CURSOR        equ 1
RDCU_LOGX_OLDEST        equ 2
RDCU_LOGX_MIN           equ 64
RDCU_LOGX_MAGIC         equ 584C4452h
RDCU_LOGX_H_TOTAL       equ 3
RDCU_LOGX_H_FLAGS       equ 4
RDCU_LOGX_H_ENTRY       equ 5
RDCU_LOGX_H_ENTRIES     equ 6
RDCU_LOGX_H_AT          equ 7
RDCU_LOGX_H_NEEDED      equ 11
RDCU_LOGX_F_HEADER_ONLY equ 01h
RDCU_LOGX_F_CUT         equ 04h
RDCU_LOGX_E_KIND        equ 0
RDCU_LOGX_E_FLAGS       equ 3
RDCU_LOGX_E_OFFSET      equ 4
RDCU_LOGX_E_BYTES       equ 5
RDCU_LOGX_E_EPOCH       equ 6
RDCU_LOGX_E_FIRST       equ 7
RDCU_LOGX_E_NEXT        equ 8
RDCU_LOGX_E_LOST        equ 9
RDCU_LOGX_K_TEXT        equ 1
RDCU_LOGX_K_COUNTS      equ 2
; Guide: Sound and cameras: API.TXT, "Sound" and "Cameras"
RDCU_FN_AUD_DEVS        equ 0050h
RDCU_FN_AUD_OPEN        equ 0051h
RDCU_FN_AUD_CTL         equ 0052h
RDCU_FN_AUD_MIX         equ 0053h
RDCU_FN_AUD_MIDI        equ 0054h
RDCU_FN_AUD_VOLS        equ 0056h
RDCU_FN_AUD_MIDIIN      equ 0058h
RDCU_FN_CAM_DEVS        equ 0060h
RDCU_FN_CAM_MODES       equ 0061h
RDCU_FN_CAM_START       equ 0062h
RDCU_FN_CAM_STOP        equ 0063h
RDCU_FN_CAM_FRAME       equ 0064h

; RDCU_FN_USBEJECT answered RDCU_E_DENIED: retlen says why
RDCU_EJECT_BIOS         equ 0
RDCU_EJECT_FILES        equ 1
RDCU_EJECT_WINDOWS      equ 2
RDCU_EJECT_BUSY         equ 3
RDCU_EJECT_UNKNOWN      equ 4
RDCU_EJECT_FULL         equ 5

; Guide: USB transfers: API.TXT, "USB transfers"
; Generic USB transfers (record 0045).
RDCU_FN_USB_OPEN                        equ 0A0h
RDCU_FN_USB_CLOSE                       equ 0A1h
RDCU_FN_USB_CONTROL                     equ 0A2h
RDCU_FN_USB_IDENT                       equ 0A3h
RDCU_FN_USB_XFER                        equ 0A4h
RDCU_FN_USB_RESETEP                     equ 0A5h
RDCU_FN_USB_BENCH                       equ 0A6h
RDCU_FN_USB_READQ                       equ 0A7h
RDCU_FN_USB_POLL                        equ 0A8h
RDCU_FN_USB_CANCEL                      equ 0A9h
RDCU_USB_RESERVED_FIRST                 equ 0AAh
RDCU_USB_RESERVED_LAST                  equ 0AFh
RDCU_USB_HANDLE_BIT                     equ 080000000h
RDCU_USB_OPEN_FLAGS_MASK                equ 0FFFFh
RDCU_USB_OPEN_LEASE_SHIFT               equ 16
RDCU_USB_LEASE_DEFAULT                  equ 60
RDCU_USB_LEASE_MIN                      equ 60
RDCU_USB_LEASE_MAX                      equ 600
RDCU_USB_IDENT_ELIGIBLE                 equ 1
RDCU_USB_IDENT_QUEUEOK                  equ 2
RDCU_USB_IDENT_OWNED                    equ 4
RDCU_USB_POLL_LARGE                     equ 1
RDCU_USB_CONTROL_MAX                    equ 4096
RDCU_USB_DATA_MAX                       equ 65536
RDCU_USB_TIMEOUT_MAX                    equ 60000

RDCU_VOLS_GET           equ 0
RDCU_VOLS_SET           equ 1
RDCU_VOLS_PATH          equ 2
RDCU_VOLS_MAX           equ 16
RDCU_VOLS_PATHMAX       equ 128

; Guide: Options: API.TXT, "RDCU_FN_SETOPT"
RDCU_OPT_DEBUG          equ 4
RDCU_OPT_SPEED          equ 5
RDCU_OPT_ASK            equ 0FFFFFFFFh
RDCU_OPT_DEBUGMIN       equ 1
RDCU_OPT_DEBUGMAX       equ 4
RDCU_OPT_SPEEDMIN       equ 25
RDCU_OPT_SPEEDMAX       equ 400

; Guide: Status codes: API.TXT, "Status codes"
RDCU_E_OK               equ 0
RDCU_E_BADFN            equ 1
RDCU_E_NODEV            equ 2
RDCU_E_IO               equ 3
RDCU_E_SMALL            equ 4
RDCU_E_BUSY             equ 5
RDCU_E_NOCORE           equ 6
RDCU_E_AWAY             equ 7
RDCU_E_DENIED           equ 8
RDCU_E_BADARG                           equ 9
RDCU_E_PENDING                          equ 10
RDCU_E_USBSTALL                         equ 11
RDCU_E_XFERTIMEOUT                      equ 12
RDCU_E_XFERCANCEL                       equ 13
RDCU_E_UNSUPPORTED                      equ 14

; Guide: The request block: API.TXT, "The call"
RDCU_REQ_FN             equ 0
RDCU_REQ_STATUS         equ 2
RDCU_REQ_ARG0           equ 4
RDCU_REQ_ARG1           equ 8
RDCU_REQ_ARG2           equ 12
RDCU_REQ_BUFLEN         equ 16
RDCU_REQ_RETLEN         equ 20
RDCU_REQ_BUF            equ 24
RDCU_REQ_RSV            equ 28
RDCU_REQ_BYTES          equ 32

RDCU_INFO_VERSION       equ 0
RDCU_INFO_STATE         equ 2
RDCU_INFO_FIRSTDRIVE    equ 3
RDCU_INFO_CONTRACT      equ 4
RDCU_INFO_OPTS          equ 8
RDCU_INFO_OWN           equ 12
RDCU_INFO_CORECOMMIT    equ 16
RDCU_INFO_CLASSCOMMIT   equ 36
RDCU_INFO_BUILD         equ 56
RDCU_INFO_HCSERVED      equ 88
RDCU_INFO_HCLEFT        equ 89
RDCU_INFO_DEVICES       equ 90
RDCU_INFO_DISKS         equ 91
RDCU_INFO_UNITS         equ 92
RDCU_INFO_KEYBOARDS     equ 93
RDCU_INFO_POINTERS      equ 94
RDCU_INFO_POOLFREE      equ 96
RDCU_INFO_UPTIME        equ 100
RDCU_INFO_BYTES01       equ 104
RDCU_INFO_CDDRIVES      equ 104
RDCU_INFO_BYTES         equ 108

RDCU_CDREQ_MIN          equ 13

; interface 0.3: the DOS tool's functions (record 0007, section 12)
RDCU_ID_HC              equ 4000h
RDCU_ID_PORT            equ 8000h
RDCU_UN_HC              equ 1
RDCU_UN_DEV             equ 2
RDCU_UN_PORT            equ 3
RDCU_UD_NONE            equ 0
RDCU_UD_HUB             equ 1
RDCU_UD_KBD             equ 2
RDCU_UD_MOUSE           equ 3
RDCU_UD_BOT             equ 4
RDCU_UD_UAS             equ 5
RDCU_UD_HIDOTHER        equ 6
RDCU_UD_AUDIO           equ 7
RDCU_UD_MIDI            equ 8
RDCU_UD_TABLET          equ 9
RDCU_UD_VIDEO           equ 10
RDCU_HCT_UHCI           equ 1
RDCU_HCT_OHCI           equ 2
RDCU_HCT_EHCI           equ 3
RDCU_HCT_XHCI           equ 4
RDCU_PS_CONNECT         equ 00000001h
RDCU_PS_ENABLE          equ 00000002h
RDCU_PS_POWER           equ 00000008h
RDCU_PS_OVERCURRENT     equ 00000010h
RDCU_PS_COMPANION       equ 00000080h
RDCU_PS_SAFE            equ 00800000h
RDCU_PS_STATE_SHIFT     equ 24
RDCU_PST_EMPTY          equ 0
RDCU_PST_CONNECTING     equ 1
RDCU_PST_ACTIVE         equ 2
RDCU_PST_COMPANION      equ 4
RDCU_NODE_TYPE          equ 0
RDCU_NODE_DEPTH         equ 1
RDCU_NODE_SPEED         equ 2
RDCU_NODE_PORT          equ 3
RDCU_NODE_ID            equ 4
RDCU_NODE_PARENT        equ 6
RDCU_NODE_VID           equ 8
RDCU_NODE_PID           equ 10
RDCU_NODE_BCD           equ 12
RDCU_NODE_BCDUSB        equ 14
RDCU_NODE_CLS           equ 16
RDCU_NODE_NPORTS        equ 20
RDCU_NODE_DRIVER        equ 21
RDCU_NODE_HCTYPE        equ 22
RDCU_NODE_CONFIG        equ 23
RDCU_NODE_MAXPOWER      equ 24
RDCU_NODE_IFACES        equ 26
RDCU_NODE_PORTSTATUS    equ 28
RDCU_NODE_PCILOC        equ 40
RDCU_NODE_MMIO          equ 44
RDCU_NODE_IRQ           equ 48
RDCU_NODE_LUNS          equ 49
RDCU_NODE_LETTERS       equ 52
RDCU_NODE_MANUF         equ 60
RDCU_NODE_PRODUCT       equ 92
RDCU_NODE_SERIAL        equ 132
RDCU_NODE_BYTES         equ 156
RDCU_HC_SERVED          equ 0
RDCU_HC_SWITCH          equ 1
RDCU_HC_OTHER           equ 2       ; legacy other-driver state, reserved by the DOS driver
RDCU_HC_BIOS            equ 3
RDCU_HC_ABOVE4G         equ 4
RDCU_HC_FAILED          equ 5
RDCU_HC_KEPTOFF         equ 6
RDCU_HC_NOTTAKEN        equ 7
RDCU_HC_STOPPED         equ 8
RDCU_HC_TYPE            equ 0
RDCU_HC_STATE           equ 1
RDCU_HC_IRQ             equ 2
RDCU_HC_EHCI            equ 3
RDCU_HC_PCILOC          equ 4
RDCU_HC_VID             equ 6
RDCU_HC_DID             equ 8
RDCU_HC_PORTS           equ 10
RDCU_HC_NODE            equ 11
RDCU_HC_BASE            equ 12
RDCU_HC_BASEHI          equ 16
RDCU_HC_WHY             equ 20
RDCU_HC_BYTES           equ 32
RDCU_HCW_TAKEN          equ 0
RDCU_HCW_NOHC           equ 1
RDCU_HCW_NOTHC          equ 2
RDCU_HCW_WINUSB         equ 3       ; reserved, formerly the WINUSB reason
RDCU_HCW_BADSW          equ 4
RDCU_HCW_NOMSC          equ 5
RDCU_HCW_TYPESW         equ 6
RDCU_HCW_BOOTDISK       equ 8
RDCU_HC_MAX             equ 16
RDCU_IN_KBD             equ 01h
RDCU_IN_MOUSE           equ 02h
RDCU_IN_TABLET          equ 04h
RDCU_INF_NOHID          equ 0001h
RDCU_INF_NOKBC          equ 0002h
RDCU_INF_WHEEL          equ 0004h
RDCU_INF_WINMBOX        equ 0008h
RDCU_INF_AUXBIOS        equ 0010h
RDCU_INF_MBOX           equ 0020h
RDCU_IN_KEYBOARDS       equ 0
RDCU_IN_POINTERS        equ 1
RDCU_IN_NDEV            equ 2
RDCU_IN_LOCKS           equ 3
RDCU_IN_SPEED           equ 4
RDCU_IN_FLAGS           equ 6
RDCU_IN_MFLAGS          equ 8
RDCU_IN_WHEELW          equ 10
RDCU_IN_DEV             equ 12
RDCU_IN_MAXDEV          equ 8
RDCU_IN_BYTES           equ 48
RDCU_DISK_INDEX         equ 0
RDCU_DISK_KIND          equ 1
RDCU_DISK_PRESENT       equ 2
RDCU_DISK_SHARED        equ 3
RDCU_DISK_SECLO         equ 4
RDCU_DISK_SECHI         equ 8
RDCU_DISK_SSIZE         equ 12
RDCU_DISK_MODEL         equ 32
RDCU_DISK_SERIAL        equ 73
RDCU_DISK_LETTERS       equ 94
RDCU_DISK_USBDEV        equ 104
RDCU_DISK_BYTES         equ 106
RDCU_UNIT_TYPE          equ 0
RDCU_UNIT_STATE         equ 1
RDCU_UNIT_DISK          equ 2
RDCU_UNIT_PART          equ 3
RDCU_UNIT_LBA           equ 12
RDCU_UNIT_SECTORS       equ 16
RDCU_UNIT_BPB           equ 28
RDCU_UNIT_LABEL         equ 53
RDCU_UNIT_BYTES         equ 64
RDCU_UT_NONE            equ 0
RDCU_UT_FIXED           equ 1
RDCU_UT_SLOT            equ 2
RDCU_US_PRESENT         equ 01h
RDCU_US_CHANGED         equ 02h
RDCU_US_WPROT           equ 04h
RDCU_US_EJECTED         equ 08h
RDCU_US_FOREIGN         equ 10h
RDCU_US_TAKEN           equ 20h
RDCU_BM_DISK            equ 0
RDCU_BM_SECTORS         equ 8
RDCU_BM_SECTORSHI       equ 40
RDCU_BM_BYTES02         equ 72
RDCU_BM_DRIVES          equ 72
RDCU_BM_FLAGS           equ 104
RDCU_BM_BYTES           equ 108
RDCU_BM_KNOWN           equ 0001h

; sound (record 0035, sections 2 and 3; questions 831, 832 and 836)
RDCU_RING_MAGIC         equ 47524452h   ; 'RDRG' in memory order
RDCU_RF_UNDERRUN        equ 0001h
RDCU_RF_OVERRUN         equ 0002h
RDCU_RF_GONE            equ 0004h
RDCU_RING_SIZE          equ 4
RDCU_RING_WR            equ 8
RDCU_RING_RD            equ 12
RDCU_RING_POS           equ 16
RDCU_RING_FLAGS         equ 20
RDCU_RING_RSV           equ 24
RDCU_RING_BYTES         equ 32
RDCU_AC_OUT             equ 01h
RDCU_AC_IN              equ 02h
RDCU_AC_MIDI            equ 04h
RDCU_AC_SYNTH           equ 08h
RDCU_AC_MIDIIN          equ 10h
; the mixer settings of RDCU_FN_AUD_VOLS (record 0035, section 5)
RDCU_MX_MASTER          equ 0
RDCU_MX_WAVE            equ 1
RDCU_MX_SYNTH           equ 2
RDCU_MX_INPUT           equ 3
RDCU_MX_CD              equ 4
RDCU_MX_LINE            equ 5
RDCU_MX_COUNT           equ 6
RDCU_AS_NONE            equ 0
RDCU_AC_START           equ 1
RDCU_AC_PAUSE           equ 2
RDCU_AC_RESET           equ 3
RDCU_AC_CLOSE           equ 4
RDCU_AC_VOLUME          equ 5
RDCU_AS_MIC             equ 01h
RDCU_AS_LINE            equ 02h
RDCU_AS_CD              equ 04h
RDCU_AS_AUX             equ 08h
RDCU_AS_MIX             equ 10h
; the mixer's controls, RDCU_FN_AUD_VOLS's arg0 and a device's type (record 0035)
RDCU_MX_INGAIN          equ 3
RDCU_MX_SRC             equ 100h
RDCU_MX_MUTE            equ 101h
RDCU_AUD_SET            equ 80000000h
RDCU_AUDT_HDA           equ 1
RDCU_AUDT_AC97          equ 2
RDCU_AUDT_USB           equ 3
RDCU_AUDDEV_ID          equ 0
RDCU_AUDDEV_TYPE        equ 1
RDCU_AUDDEV_CAPS        equ 2
RDCU_AUDDEV_INSRCS      equ 3
RDCU_AUDDEV_RATE        equ 4
RDCU_AUDDEV_VID         equ 8
RDCU_AUDDEV_PID         equ 10
RDCU_AUDDEV_INSRC       equ 12
RDCU_AUDDEV_HWVOL       equ 13
RDCU_AUDDEV_GONE        equ 14
RDCU_AUDDEV_NAME        equ 16
RDCU_AUDDEV_BYTES       equ 64
RDCU_VOLREC_KEY         equ 0
RDCU_VOLREC_VOL         equ 4
RDCU_VOLREC_INSRC       equ 28
RDCU_VOLREC_MUTE        equ 29
RDCU_VOLREC_BYTES       equ 32

; cameras (record 0036, section 2; question 838)
RDCU_CAM_YUY2           equ 1
RDCU_CAM_MJPEG          equ 2
RDCU_CAM_NV12           equ 3
RDCU_CAMDEV_ID          equ 0
RDCU_CAMDEV_NMODES      equ 1
RDCU_CAMDEV_GONE        equ 2
RDCU_CAMDEV_ACTIVE      equ 3
RDCU_CAMDEV_USBDEV      equ 4
RDCU_CAMDEV_NAME        equ 6
RDCU_CAMDEV_BYTES       equ 70
RDCU_CAMMODE_FMT        equ 0
RDCU_CAMMODE_FRAME      equ 1
RDCU_CAMMODE_TYPE       equ 2
RDCU_CAMMODE_W          equ 4
RDCU_CAMMODE_H          equ 6
RDCU_CAMMODE_INTERVAL   equ 8
RDCU_CAMMODE_MAXSIZE    equ 12
RDCU_CAMMODE_BYTES      equ 16
RDCU_FRAME_SEQ          equ 0
RDCU_FRAME_SIZE         equ 4
RDCU_FRAME_W            equ 8
RDCU_FRAME_H            equ 10
RDCU_FRAME_TYPE         equ 12
RDCU_FRAME_BYTES        equ 16

; Thunderbolt and USB4 (record 0034, section 7.1; interface 0.7)
RDCU_TN_HOST            equ 1
RDCU_TN_ROUTER          equ 2
RDCU_TN_ADAPTER         equ 3
RDCU_TN_TUNNEL          equ 4
RDCU_TN_ICMDEV          equ 5
RDCU_TNF_USB4           equ 01h
RDCU_TNF_ACTIVE         equ 02h
RDCU_TNF_FIRMWARE       equ 04h
RDCU_TNF_APPROVED       equ 08h
RDCU_TNF_TBT            equ 40h
RDCU_TNF_MODESHIFT      equ 4
RDCU_TNF_MODEMASK       equ 30h
RDCU_TM_NONE            equ 0
RDCU_TM_SOFTWARE        equ 1
RDCU_TM_FIRMWARE        equ 2
RDCU_TT_LANE            equ 0
RDCU_TT_PCIE            equ 1
RDCU_TT_USB3            equ 2
RDCU_TT_DP              equ 14
RDCU_LS_DISABLED        equ 0
RDCU_LS_TRAINING        equ 1
RDCU_LS_CL0             equ 2
RDCU_LS_CLD             equ 7
RDCU_TV_WHOLE           equ 0
RDCU_TV_BUSY            equ 1
RDCU_TV_NOTBUILT        equ 2
RDCU_TV_NOHANDLE        equ 3
RDCU_TV_SHORT           equ 4
RDCU_TV_NOROOM          equ 5
RDCU_TV_BADVIEW         equ 6
RDCU_TN_NONE8           equ 0FFh
RDCU_TN_NONE16          equ 0FFFFh
RDCU_TN_NONE32          equ 0FFFFFFFFh
RDCU_TNO_TYPE           equ 0
RDCU_TNO_DEPTH          equ 1
RDCU_TNO_PORT           equ 2
RDCU_TNO_FLAGS          equ 3
RDCU_TNO_VENDOR         equ 4
RDCU_TNO_DEVICE         equ 6
RDCU_TNO_ROUTELO        equ 8
RDCU_TNO_ROUTEHI        equ 12
RDCU_TNO_TUNNEL         equ 16
RDCU_TNO_SRC            equ 17
RDCU_TNO_DST            equ 18
RDCU_TNO_NHOPS          equ 19
RDCU_TNO_BWUP           equ 20
RDCU_TNO_BWDOWN         equ 24
RDCU_TNO_NAME           equ 28
RDCU_TNO_BYTES          equ 64

; The packed structures of the native generic USB calls.
RDCU_USBIDENT_GENERATION                equ 0
RDCU_USBIDENT_MAX_TRANSFER              equ 4
RDCU_USBIDENT_MAX_CONTROL               equ 8
RDCU_USBIDENT_FLAGS                     equ 10
RDCU_USBIDENT_VID                       equ 12
RDCU_USBIDENT_PID                       equ 14
RDCU_USBIDENT_BYTES                     equ 16
struc rdcu_usbident
    .generation: resd 1
    .max_transfer: resd 1
    .max_control: resw 1
    .flags: resw 1
    .vid: resw 1
    .pid: resw 1
endstruc
%if rdcu_usbident_size != RDCU_USBIDENT_BYTES || \
    rdcu_usbident.generation != RDCU_USBIDENT_GENERATION || \
    rdcu_usbident.max_transfer != RDCU_USBIDENT_MAX_TRANSFER || \
    rdcu_usbident.max_control != RDCU_USBIDENT_MAX_CONTROL || \
    rdcu_usbident.flags != RDCU_USBIDENT_FLAGS || \
    rdcu_usbident.vid != RDCU_USBIDENT_VID || \
    rdcu_usbident.pid != RDCU_USBIDENT_PID
    %error rdcu_usbident layout
%endif

RDCU_USBBENCH_BYTES_PER_TRANSFER        equ 0
RDCU_USBBENCH_COUNT                     equ 4
RDCU_USBBENCH_TIMEOUT_MS                equ 8
RDCU_USBBENCH_DEPTH                     equ 12
RDCU_USBBENCH_RESERVED                  equ 14
RDCU_USBBENCH_BYTES                     equ 16
struc rdcu_usbbench
    .bytes_per_transfer: resd 1
    .count: resd 1
    .timeout_ms: resd 1
    .depth: resw 1
    .reserved: resw 1
endstruc
%if rdcu_usbbench_size != RDCU_USBBENCH_BYTES || \
    rdcu_usbbench.bytes_per_transfer != RDCU_USBBENCH_BYTES_PER_TRANSFER || \
    rdcu_usbbench.count != RDCU_USBBENCH_COUNT || \
    rdcu_usbbench.timeout_ms != RDCU_USBBENCH_TIMEOUT_MS || \
    rdcu_usbbench.depth != RDCU_USBBENCH_DEPTH || \
    rdcu_usbbench.reserved != RDCU_USBBENCH_RESERVED
    %error rdcu_usbbench layout
%endif

RDCU_USBBENCH_RESULT_BYTES_MOVED        equ 0
RDCU_USBBENCH_RESULT_ELAPSED_MS         equ 4
RDCU_USBBENCH_RESULT_COMPLETED          equ 8
RDCU_USBBENCH_RESULT_PEAK_ACTIVE        equ 12
RDCU_USBBENCH_RESULT_STATUS             equ 14
RDCU_USBBENCH_RESULT_BYTES              equ 16
struc rdcu_usbbench_result
    .bytes_moved: resd 1
    .elapsed_ms: resd 1
    .completed: resd 1
    .peak_active: resw 1
    .status: resw 1
endstruc
%if rdcu_usbbench_result_size != RDCU_USBBENCH_RESULT_BYTES || \
    rdcu_usbbench_result.bytes_moved != RDCU_USBBENCH_RESULT_BYTES_MOVED || \
    rdcu_usbbench_result.elapsed_ms != RDCU_USBBENCH_RESULT_ELAPSED_MS || \
    rdcu_usbbench_result.completed != RDCU_USBBENCH_RESULT_COMPLETED || \
    rdcu_usbbench_result.peak_active != RDCU_USBBENCH_RESULT_PEAK_ACTIVE || \
    rdcu_usbbench_result.status != RDCU_USBBENCH_RESULT_STATUS
    %error rdcu_usbbench_result layout
%endif
