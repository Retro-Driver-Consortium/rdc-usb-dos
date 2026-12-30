/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. */
/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this file,
   You can obtain one at https://mozilla.org/MPL/2.0/. */

/* The programmer's guide: docs/using/GUIDE.TXT, INTEGR.TXT and API.TXT */
/* in the source, GUIDE.TXT, INTEGR.TXT and API.TXT in the download's DEV folder. */

/* rdcuapi.h - the DOS driver's programming interface on INT 2Fh, for C (16- and
   32-bit): the codes, the errors, the request block, the public block's layout and
   the structures answered.

   Written new in rdc-usb-dos (design record 0007; its questions 113 to 120, and
   design record 0011, question 177). src/include/rdcuapi.inc is the same list for
   NASM; scripts/check-api.py, run by both builds, stops the build where a name of
   one is missing from the other or their values differ.

   Finding the driver (record 0007, section 3.1): INT 2Fh with AH an id from C0h to
   FFh in turn, AL 00h and BX and CX 0; the first that answers AL FFh, BX 'RD' and
   CX 'CU' is taken where ES:DI points at a public block whose signature is RDCB
   and whose major version (DH, and the block's version's high byte) is the
   caller's. The call: AH the id, AL 01h, ES:BX a struct rdcu_apireq; the status
   comes back in the block and in AX.

   Versioning (record 0007, section 3.5): the minor grows when a function, a field
   at the end of a structure, a state or a flag is added; a structure is written
   only up to the caller's buflen, and retlen says how much was written. Until the
   first release the major is 0 and every minor is a draft. */
#ifndef RDCUAPI_H
#define RDCUAPI_H

/* Guide: Versions: INTEGR.TXT, "Versions" */
/* the interface's version: 0.1 the public block, the call, RDCU_FN_INFO and
   RDCU_FN_CDREQ; 0.2 the CD drive count appended to struct rdcu_info; 0.3 the
   DOS tool's functions (record 0007, section 12), the DOS drives' masks appended
   to struct rdcu_biosmap and RDCU_E_DENIED; 0.4 RDCU_FN_SETOPT and
   RDCU_FN_FLUSH (record 0007, section 13); 0.5 the controllers left listed by
   RDCU_FN_HCS, with why in struct rdcu_hc's byte at +20 (record 0008, section
   10.9); 0.6 the sound and camera calls' codes and structures, each call
   RDCU_E_NODEV until its core arrives (records 0035 and 0036, steps S1 and C1),
   RDCU_FN_AUD_VOLS, the saved mixer settings, served by the driver alone
   (record 0035, section 5); 0.7 RDCU_FN_TBTREE and struct rdcu_tbnode
   (record 0034, section 7.1); 0.8 RDCU_FN_LOGX, the log's combined export
   (record 0007, section 16); 0.9 the generic USB transfer range 00A0h-00AFh:
   OPEN, CLOSE, CONTROL, IDENT, XFER, RESETEP, BENCH, READQ, POLL and CANCEL
   at 00A0h-00A9h, with 00AAh-00AFh reserved. These calls are published only
   in a build with RDCU_API_V09=1 (record 0045). That build also serves
   0.10 serial PORTS and RATE at 0080h-0081h (record 0047) and assigns
   0090h-0092h to the 0.11 shell pointer requests (record 0049), and 0083h to the 0.12 shell
   serial exchange (record 0016, section 14.4). 0.13 serves the sound calls
   0050h-0054h and 0058h on the DOS image (record 0035, section 2). */
#define RDCU_API_MAJOR          0
/* every name below is defined whatever a caller defines; RDCU_API_V09=0 is the
   driver build's own switch for its 0.8 comparison image and lowers the version
   alone */
#if defined(RDCU_API_V09) && !RDCU_API_V09
#define RDCU_API_MINOR          8
#define RDCU_API_VERSION        0x0008
#else
#define RDCU_API_MINOR          13
#define RDCU_API_VERSION        0x000D
#endif

/* Shell pointer requests and report layout (record 0049, sections 2 and 3). */
/* Guide: Serial exchange: API.TXT, "Serial exchange" */
/* Serial exchange and staging spans (design record 0016, sections 14.4 and 14.5). */
#define RDCU_API_VERSION_12                          12
#define RDCU_FN_SER_XFER                             0x0083
#define RDCU_AL_SER_STAGE                            4

#define RDCU_SERXFER_TOKEN                           0
#define RDCU_SERXFER_BAUD                            4
#define RDCU_SERXFER_DATA_BITS                       8
#define RDCU_SERXFER_PARITY                          9
#define RDCU_SERXFER_STOP_CODE                       10
#define RDCU_SERXFER_PARITY_CHECK                    11
#define RDCU_SERXFER_SETTINGS_COUNT                  12
#define RDCU_SERXFER_FLOW                            14
#define RDCU_SERXFER_XON                             16
#define RDCU_SERXFER_XOFF                            17
#define RDCU_SERXFER_XON_LIM                         18
#define RDCU_SERXFER_XOFF_LIM                        20
#define RDCU_SERXFER_ROOT_PSP                        22
#define RDCU_SERXFER_TX_OFF                          24
#define RDCU_SERXFER_TX_SEG                          26
#define RDCU_SERXFER_TX_COUNT                        28
#define RDCU_SERXFER_RX_OFF                          30
#define RDCU_SERXFER_RX_SEG                          32
#define RDCU_SERXFER_RX_ROOM                         34
#define RDCU_SERXFER_ACK_OVERRUN                     36
#define RDCU_SERXFER_ACK_PARITY                      37
#define RDCU_SERXFER_ACK_FRAMING                     38
#define RDCU_SERXFER_ACK_BREAK                       39
#define RDCU_SERXFER_FLAGS                           40
#define RDCU_SERXFER_USER_RX_CAPACITY                42
#define RDCU_SERXFER_USER_RX_FREE                    44
#define RDCU_SERXFER_ACK_CTS                         46
#define RDCU_SERXFER_ACK_DSR                         47
#define RDCU_SERXFER_ACK_RI_END                      48
#define RDCU_SERXFER_ACK_DCD                         49
#define RDCU_SERXFER_MANUAL                          50
#define RDCU_SERXFER_INPUT_RSV                       51
#define RDCU_SERXFER_OUT_TOKEN                       52
#define RDCU_SERXFER_PRESENT                         56
#define RDCU_SERXFER_GENERATION                      57
#define RDCU_SERXFER_LIFECYCLE                       58
#define RDCU_SERXFER_MODEM                           59
#define RDCU_SERXFER_LINE_EVENTS                     60
#define RDCU_SERXFER_MODEM_DELTAS                    61
#define RDCU_SERXFER_OVERRUN                         62
#define RDCU_SERXFER_PARITY_EVENT                    63
#define RDCU_SERXFER_FRAMING                         64
#define RDCU_SERXFER_BREAK_EVENT                     65
#define RDCU_SERXFER_CTS                             66
#define RDCU_SERXFER_DSR                             67
#define RDCU_SERXFER_RI_END                          68
#define RDCU_SERXFER_DCD                             69
#define RDCU_SERXFER_TX_TAKEN                        70
#define RDCU_SERXFER_RX_RETURNED                     72
#define RDCU_SERXFER_TX_CORE                         74
#define RDCU_SERXFER_TX_INFLIGHT                     76
#define RDCU_SERXFER_TX_RING                         78
#define RDCU_SERXFER_WORK                            80
#define RDCU_SERXFER_FLOW_STATE                      81
#define RDCU_SERXFER_GATES                           82
#define RDCU_SERXFER_OUT_RSV                         83
#define RDCU_SERXFER_SETTINGS_PUBLISHED              84
#define RDCU_SERXFER_SETTINGS_APPLIED                86
#define RDCU_SERXFER_TX_PURGE_PUBLISHED              88
#define RDCU_SERXFER_RX_PURGE_PUBLISHED              89
#define RDCU_SERXFER_TX_PURGE_APPLIED                90
#define RDCU_SERXFER_RX_PURGE_APPLIED                91
#define RDCU_SERXFER_TAIL_RSV                        92
#define RDCU_SERXFER_BYTES                           96
#define RDCU_SERXFER_SLOTS                           4

#define RDCU_SERXFER_OP_TRANSFER                     0
#define RDCU_SERXFER_OP_TAKE                         1
#define RDCU_SERXFER_OP_RELEASE                      2
#define RDCU_SERXFER_OP_STATUS                       3
#define RDCU_SERXFER_OP_LEASE                        4

#define RDCU_SERXFER_LEASE_HOLD                      0
#define RDCU_SERXFER_LEASE_RENEW                     1

#define RDCU_SERXFER_F_RING_ONLY                     1
#define RDCU_SERXFER_F_SETTINGS                      2
#define RDCU_SERXFER_F_PURGE_TX                      4
#define RDCU_SERXFER_F_PURGE_RX                      8
#define RDCU_SERXFER_F_DTR                           16
#define RDCU_SERXFER_F_RTS                           32
#define RDCU_SERXFER_F_BREAK                         64
#define RDCU_SERXFER_F_RETAKE                        128
#define RDCU_SERXFER_F_REPLAY                        256
#define RDCU_SERXFER_F_KNOWN                         511

#define RDCU_SERXFER_MANUAL_NONE                     0
#define RDCU_SERXFER_MANUAL_SETXOFF                  1
#define RDCU_SERXFER_MANUAL_SETXON                   2
#define RDCU_SERXFER_MANUAL_SETRTS                   3
#define RDCU_SERXFER_MANUAL_CLRRTS                   4
#define RDCU_SERXFER_MANUAL_SETDTR                   5
#define RDCU_SERXFER_MANUAL_CLRDTR                   6

#define RDCU_SERXFER_LIFE_AWAY                       0
#define RDCU_SERXFER_LIFE_ABSENT                     1
#define RDCU_SERXFER_LIFE_PRESENT                    2

#define RDCU_SERXFER_WORK_RAN                        1
#define RDCU_SERXFER_WORK_OWED                       2
#define RDCU_SERXFER_WORK_STAGED                     4
#define RDCU_SERXFER_WORK_READY                      8
#define RDCU_SERXFER_WORK_MISMATCH                   32

#define RDCU_SERXFER_FLOW_REMOTE_HOLD                1
#define RDCU_SERXFER_FLOW_XOFF_SENT                  2
#define RDCU_SERXFER_FLOW_TX_HALTED                  4
#define RDCU_SERXFER_FLOW_BRIDGE_IDLE                8
#define RDCU_SERXFER_FLOW_MANUAL_HOLD                16

#define RDCU_SERXFER_GATE_TX_PURGED                  1
#define RDCU_SERXFER_GATE_RX_PURGED                  2
#define RDCU_SERXFER_GATE_INITIAL_RELEASED           4
#define RDCU_SERXFER_GATE_SETTINGS_FAILED            8

#define RDCU_SERXFER_LINE_OVERRUN                    1
#define RDCU_SERXFER_LINE_PARITY                     2
#define RDCU_SERXFER_LINE_FRAMING                    4
#define RDCU_SERXFER_LINE_BREAK                      8
#define RDCU_SERXFER_LINE_ATTRIBUTED                 128

#define RDCU_SERXFER_MODEM_CTS                       1
#define RDCU_SERXFER_MODEM_DSR                       2
#define RDCU_SERXFER_MODEM_RI_END                    4
#define RDCU_SERXFER_MODEM_DCD                       8

#define RDCU_SERXFER_STAGE_REQ                       0x0000
#define RDCU_SERXFER_STAGE_RESULT                    0x0020
#define RDCU_SERXFER_STAGE_TX                        0x00A0
#define RDCU_SERXFER_STAGE_RX                        0x04A0
#define RDCU_SERXFER_STAGE_END                       0x0CA0
#define RDCU_SERXFER_STAGE_BYTES                     0x1000

/* Guide: Pointer sources: API.TXT, "Pointer sources" */
#define RDCU_API_VERSION_11              11
#define RDCU_FN_PTR_REGISTER             0x90
#define RDCU_FN_PTR_WITHDRAW             0x91
#define RDCU_FN_PTR_MAILBOX              0x92
#define RDCU_PTR_MARKER                  0x5054

#define RDCU_PTR_ID_NONE                 0
#define RDCU_PTR_ID_USB                  1
#define RDCU_PTR_ID_WINHID               2
#define RDCU_PTR_ID_BIOS                 3

#define RDCU_PTR_F_AUX                   1
#define RDCU_PTR_F_ROUTE                 2
#define RDCU_PTR_F_DISJOINT              4
#define RDCU_PTR_F_KNOWN                 7

#define RDCU_PTR_PROTO                   1
#define RDCU_PTR_NAME_BYTES              16
#define RDCU_PTR_REPORT_BYTES            16
#define RDCU_PTR_REPORT_DX               0
#define RDCU_PTR_REPORT_DY               2
#define RDCU_PTR_REPORT_ABSX             4
#define RDCU_PTR_REPORT_ABSY             6
#define RDCU_PTR_REPORT_WHEEL            8
#define RDCU_PTR_REPORT_BUTTONS          9
#define RDCU_PTR_REPORT_ID               10
#define RDCU_PTR_REPORT_FLAGS            11
#define RDCU_PTR_REPORT_SEQ              12

#define RDCU_PTR_REPORT_F_ABS            1
#define RDCU_PTR_REPORT_F_OVERRUN        2
#define RDCU_PTR_BTN_LEFT                1
#define RDCU_PTR_BTN_RIGHT               2
#define RDCU_PTR_BTN_MIDDLE              4
#define RDCU_PTR_BTN_BACK                8
#define RDCU_PTR_BTN_FORWARD             16

#define RDCU_PTR_OP_PUT                  0
#define RDCU_PTR_OP_RENEW                1
#define RDCU_PTR_OP_READ                 2
#define RDCU_PTR_OP_CLOSE                3
#define RDCU_PTR_OP_START                4
#define RDCU_PTR_OP_ACKDIS               5

#define RDCU_PTR_LEASE_TICKS             36
#define RDCU_PTR_RENEW_TICKS             9
#define RDCU_PTR_CLAIM_TICKS             9
#define RDCU_PTR_TICK_WRAP               0x1800B0
#define RDCU_PTR_CALL_BYTES              52
#define RDCU_API_VERSION_09             0x9

/* Guide: Serial ports: API.TXT, "Serial ports" */
/* Serial port view (record 0047). */
#define RDCU_API_VERSION_10         10
#define RDCU_FN_SER_PORTS           128
#define RDCU_FN_SER_RATE            129
#define RDCU_SER_RESERVED_KICK      130
#define RDCU_SERPORT_BYTES          32
#define RDCU_SERPORT_INDEX          0
#define RDCU_SERPORT_COM            1
#define RDCU_SERPORT_STATE          2
#define RDCU_SERPORT_KIND           3
#define RDCU_SERPORT_ID             4
#define RDCU_SERPORT_VID            6
#define RDCU_SERPORT_PID            8
#define RDCU_SERPORT_RESERVED       10
#define RDCU_SERPORT_RATE           12
#define RDCU_SERPORT_SEGMENT        16
#define RDCU_SERPORT_OFFSET         18
#define RDCU_SERPORT_NAME           20
#define RDCU_SER_STATE_PRESENT      1
#define RDCU_SER_STATE_OPEN         2
#define RDCU_SER_STATE_FOSSIL       4
#define RDCU_SER_KIND_UNKNOWN       0
#define RDCU_SER_KIND_ACM           1
#define RDCU_SER_KIND_FTDI          2
#define RDCU_SER_KIND_PL2303        3
#define RDCU_SER_KIND_CP210X        4
#define RDCU_SER_KIND_CH34X         5

/* Guide: Finding the driver: API.TXT, "Finding the driver" */
/* the installation answer (AL 00h) */
#define RDCU_MX_FIRST           0xC0    /* the first id asked */
#define RDCU_MX_BX              0x4452  /* 'RD': the bytes R D in memory order */
#define RDCU_MX_CX              0x5543  /* 'CU' */
/* RDCUWAPI.COM's answer on WINUSB's id D4h (record 0007, section 14; question 704):
   CX 'WA' beside WINUSB's AL FFh and BX 3357h, where WINUSB gives CX back as it came;
   a caller that asks D4h with CX 0 tells this program from WINUSB by it */
#define RDCU_WAPI_CX            0x4157  /* 'WA' */

/* the public block ES:DI points at (record 0007, section 3.2) */
#define RDCU_PB_SIG             0       /* 4 bytes, R D C B */
#define RDCU_PB_VERSION         4       /* word, the interface's version */
#define RDCU_PB_SIZE            6       /* word, the header's size in bytes */
#define RDCU_PB_ID              8       /* byte, the multiplex id */
#define RDCU_PB_STATE           9       /* byte, RDCU_ST_ */
#define RDCU_PB_MOUSE           10      /* word, the mouse block's offset from the block */
#define RDCU_PB_MLAYOUT         12      /* word, the mouse block's layout */
#define RDCU_PB_SEG             14      /* word, the driver's segment */
#define RDCU_PB_RSV             16      /* 4 bytes, 0 */
#define RDCU_PB_BYTES           20
#define RDCU_MB_LAYOUT          0x0001  /* the mouse block's layout (record 0006, section 3) */

/* the driver's state, in the public block and in struct rdcu_info */
#define RDCU_ST_SERVING         0
#define RDCU_ST_WINDOWS         1       /* the controllers handed over to Windows (record 0002, section 4.16) */
#define RDCU_ST_ASIDE           2       /* standing aside under a VCPI server started later (section 4.17) */
#define RDCU_ST_NOHC            3       /* no controller served */

/* the functions on AL (record 0007, section 3.3) */
#define RDCU_AL_CHECK           0x00
#define RDCU_AL_CALL            0x01
#define RDCU_AL_MOUSE           0x03    /* the Windows mouse driver's mode (record 0006, section 3) */
/* internal: begin (between this repository's own drivers; not part of the interface) */
#define RDCU_AL_BOOT            0x05    /* the link to the Windows 9x boot VxD, resident (record 0051, section 6) */
/* internal: end */

/* Guide: Function codes, each described in API.TXT */
/* the call's codes, WINUSB's values (question 114), and two new (question 116);
   built so far: */
#define RDCU_FN_INFO            0x0001
#define RDCU_FN_USBTREE         0x0010  /* struct rdcu_usbnode array */
#define RDCU_FN_USBDESC         0x0011  /* arg0 a device's id: its descriptors */
#define RDCU_FN_USBEJECT        0x0012  /* arg0 a storage device's id: stopped for removal */
#define RDCU_FN_TBTREE          0x0013  /* interface 0.7: struct rdcu_tbnode array, the Thunderbolt and USB4 view */
#define RDCU_FN_HCS             0x0014  /* struct rdcu_hc array: every USB controller on PCI */
#define RDCU_FN_INPUT           0x0015  /* struct rdcu_input */
#define RDCU_FN_DISKS           0x0020  /* struct rdcu_diskinfo array */
#define RDCU_FN_RAWREAD         0x0021  /* arg0 disk, arg1 sector, arg2 count (bit 31: count only) */
#define RDCU_FN_UNITS           0x0022  /* struct rdcu_unit array; retlen: bytes, first drive << 16 */
#define RDCU_FN_CDREQ           0x0023
#define RDCU_FN_BIOSMAP         0x0025  /* struct rdcu_biosmap */
#define RDCU_FN_LOG             0x0030  /* the log's text, from its oldest whole line */
#define RDCU_FN_SETOPT          0x0040  /* arg0 an option, arg1 its value (RDCU_OPT_ASK only asks); retlen the value in force */
#define RDCU_FN_FLUSH           0x0041  /* every disk's cache written; retlen: disks flushed, not flushed << 16 */
#define RDCU_FN_LOGX            0x0042  /* interface 0.8: arg0 RDCU_LOGX_*, arg1 and arg2 a cursor; the export image */

/* RDCU_FN_LOGX (record 0007, section 16; rdc-usb-core's design record 0037):
   the image is rdc-usb-core's export, every number a little-endian 32-bit word,
   whose header is RDCU_LOGX_MIN bytes: the header's words, a directory entry's
   words and the section kinds a reader needs, as rdc-usb-core's rdcuhost.h
   gives them (RDCU_LOGH_*, RDCU_LOGE_*, RDCU_LOG_KIND_*) */
#define RDCU_LOGX_NEWEST        0       /* arg0: the newest lines that fit */
#define RDCU_LOGX_CURSOR        1       /* the lines from arg1 (epoch) and arg2 (next) on */
#define RDCU_LOGX_OLDEST        2       /* the lines from the oldest held */
#define RDCU_LOGX_MIN           64      /* the image's header */
#define RDCU_LOGX_MAGIC         0x584C4452      /* "RDLX" */
#define RDCU_LOGX_H_TOTAL       3       /* the header's words: the image's bytes */
#define RDCU_LOGX_H_FLAGS       4
#define RDCU_LOGX_H_ENTRY       5       /* a directory entry's bytes */
#define RDCU_LOGX_H_ENTRIES     6
#define RDCU_LOGX_H_AT          7       /* the directory's offset */
#define RDCU_LOGX_H_NEEDED      11      /* a whole answer's bytes */
#define RDCU_LOGX_F_HEADER_ONLY 0x01    /* the header's flag: the header alone, NEEDED the whole size */
#define RDCU_LOGX_F_CUT         0x04    /* the header's flag: a section shortened for buflen */
#define RDCU_LOGX_E_KIND        0       /* an entry's words */
#define RDCU_LOGX_E_FLAGS       3
#define RDCU_LOGX_E_OFFSET      4
#define RDCU_LOGX_E_BYTES       5
#define RDCU_LOGX_E_EPOCH       6
#define RDCU_LOGX_E_FIRST       7
#define RDCU_LOGX_E_NEXT        8
#define RDCU_LOGX_E_LOST        9
#define RDCU_LOGX_K_TEXT        1       /* whole LF-ended lines, oldest first */
#define RDCU_LOGX_K_COUNTS      2       /* the ring's size, its records, refusals, given up, clears */

/* RDCU_FN_AUD_VOLS's arg0 (record 0035, section 5): 0 the records, buf a struct
   rdcu_volrec array answered whole or RDCU_E_SMALL (question 221); 1 the records
   set from buf/buflen; 2 the settings file's path the shell read, zero-terminated
   and at most RDCU_VOLS_PATHMAX bytes, retlen the bytes written with the zero */
#define RDCU_VOLS_GET           0
#define RDCU_VOLS_SET           1
#define RDCU_VOLS_PATH          2
#define RDCU_VOLS_MAX           16      /* the records held, WINUSB's MAXVREC */
#define RDCU_VOLS_PATHMAX       128     /* the path's bytes, the zero included */

/* Guide: Sound and cameras: API.TXT, "Sound" and "Cameras" */
/* sound (record 0035, section 2; questions 831 and 836) and cameras (record 0036,
   section 2; question 838). The codes keep WINUSB's values (question 114), so
   RDCUWAPI.COM passes them through unchanged (question 117); WINUSB's 0055h
   (Sound Blaster emulation, another package's) and 0059h (ISA cards, not USB, D4)
   are never given, and 0057h (its Windows 95/98/ME devnode) is reserved for
   Phase 11 (release 2): each answers RDCU_E_BADFN. Every
   camera call answers RDCU_E_NODEV (record 0036, step C1).
   RDCU_FN_AUD_VOLS serves the saved mixer records and their
   file's path (record 0035, section 5). */
#define RDCU_FN_AUD_DEVS        0x0050  /* struct rdcu_auddev array */
#define RDCU_FN_AUD_OPEN        0x0051  /* arg0 device | direction << 8, arg1 rate, arg2 bits | channels << 8 | float << 16; buf a ring */
#define RDCU_FN_AUD_CTL         0x0052  /* arg0 a stream, arg1 a control, arg2 its value */
#define RDCU_FN_AUD_MIX         0x0053  /* arg0 a device, arg1 a mixer control, arg2 its value */
#define RDCU_FN_AUD_MIDI        0x0054  /* arg0 a device (FFh the synthesizer), arg1 a short message or buf/buflen */
#define RDCU_FN_AUD_VOLS        0x0056  /* arg0 0 get, 1 set, 2 the settings file's path (section 5) */
#define RDCU_FN_AUD_MIDIIN      0x0058  /* arg0 a device, arg1 0 read, 1 open, 2 close; buf/buflen the bytes that arrived */
#define RDCU_FN_CAM_DEVS        0x0060  /* struct rdcu_camdev array */
#define RDCU_FN_CAM_MODES       0x0061  /* arg0 a camera: struct rdcu_cammode array */
#define RDCU_FN_CAM_START       0x0062  /* arg0 a camera, arg1 a mode */
#define RDCU_FN_CAM_STOP        0x0063  /* arg0 a camera */
#define RDCU_FN_CAM_FRAME       0x0064  /* arg0 a camera, arg1 an offset into the frame: 0 the newest */

/* Guide: USB transfers: API.TXT, "USB transfers" */
/* Generic USB transfers (record 0045). */
#define RDCU_FN_USB_OPEN                0xA0
#define RDCU_FN_USB_CLOSE               0xA1
#define RDCU_FN_USB_CONTROL             0xA2
#define RDCU_FN_USB_IDENT               0xA3
#define RDCU_FN_USB_XFER                0xA4
#define RDCU_FN_USB_RESETEP             0xA5
#define RDCU_FN_USB_BENCH               0xA6
#define RDCU_FN_USB_READQ               0xA7
#define RDCU_FN_USB_POLL                0xA8
#define RDCU_FN_USB_CANCEL              0xA9
#define RDCU_USB_RESERVED_FIRST         0xAA
#define RDCU_USB_RESERVED_LAST          0xAF
#define RDCU_USB_HANDLE_BIT             0x80000000
#define RDCU_USB_OPEN_FLAGS_MASK        0xFFFF
#define RDCU_USB_OPEN_LEASE_SHIFT       16
#define RDCU_USB_LEASE_DEFAULT          60
#define RDCU_USB_LEASE_MIN              60
#define RDCU_USB_LEASE_MAX              600
#define RDCU_USB_IDENT_ELIGIBLE         1
#define RDCU_USB_IDENT_QUEUEOK          2
#define RDCU_USB_IDENT_OWNED            4
#define RDCU_USB_POLL_LARGE             1
#define RDCU_USB_CONTROL_MAX            4096
#define RDCU_USB_DATA_MAX               65536
#define RDCU_USB_TIMEOUT_MAX            60000

/* RDCU_FN_USBEJECT answered RDCU_E_DENIED: retlen says why (record 0010, section
   24.4). 0, the only one in DOS: a BIOS disk the driver serves is on the device. */
#define RDCU_EJECT_BIOS         0
#define RDCU_EJECT_FILES        1       /* a file is open on one of its drives */
#define RDCU_EJECT_WINDOWS      2       /* it holds Windows or the temporary swap file */
#define RDCU_EJECT_BUSY         3       /* DOS is busy: a write may be under way */
#define RDCU_EJECT_UNKNOWN      4       /* whether a file is open cannot be told */
#define RDCU_EJECT_FULL         5       /* eight stopped devices are listed already */

/* Guide: Options: API.TXT, "RDCU_FN_SETOPT" */
/* RDCU_FN_SETOPT's options (WINUSB's numbers) and their bounds (record 0007,
   section 13; questions 595 and 596) */
#define RDCU_OPT_DEBUG          4       /* the log's level: 1 errors, 2 information (the default), 3 debug (/D), 4 trace */
#define RDCU_OPT_SPEED          5       /* the pointer speed, percent, as /SPEED:n */
#define RDCU_OPT_ASK            0xFFFFFFFF
#define RDCU_OPT_DEBUGMIN       1
#define RDCU_OPT_DEBUGMAX       4
#define RDCU_OPT_SPEEDMIN       25
#define RDCU_OPT_SPEEDMAX       400

/* Guide: Status codes: API.TXT, "Status codes" */
/* the errors, WINUSB's values, and RDCU_E_AWAY (question 118) */
#define RDCU_E_OK               0
#define RDCU_E_BADFN            1
#define RDCU_E_NODEV            2
#define RDCU_E_IO               3
#define RDCU_E_SMALL            4
#define RDCU_E_BUSY             5
#define RDCU_E_NOCORE           6
#define RDCU_E_AWAY             7       /* Windows has the controllers, or the driver stands aside */
#define RDCU_E_DENIED           8       /* interface 0.3: refused, nothing done (question 222) */
#define RDCU_E_BADARG                   9
#define RDCU_E_PENDING                  10
#define RDCU_E_USBSTALL                 11
#define RDCU_E_XFERTIMEOUT              12
#define RDCU_E_XFERCANCEL               13
#define RDCU_E_UNSUPPORTED              14

/* Guide: The request block: API.TXT, "The call" */
/* the request block, WINUSB's 32 bytes (question 114) */
#define RDCU_REQ_FN             0
#define RDCU_REQ_STATUS         2
#define RDCU_REQ_ARG0           4
#define RDCU_REQ_ARG1           8
#define RDCU_REQ_ARG2           12
#define RDCU_REQ_BUFLEN         16
#define RDCU_REQ_RETLEN         20
#define RDCU_REQ_BUF            24
#define RDCU_REQ_RSV            28
#define RDCU_REQ_BYTES          32

struct rdcu_apireq {
    unsigned short fn;
    unsigned short status;              /* RDCU_E_ */
    unsigned long arg0, arg1, arg2;
    unsigned long buflen;               /* bytes at buf */
    unsigned long retlen;               /* bytes written there */
    unsigned long buf;                  /* a real-mode segment:offset below 1 MB */
    unsigned long rsv;                  /* 0 */
};

/* RDCU_FN_INFO's structure (record 0007, section 3.4; record 0011, question 177);
   fields are only added at its end */
#define RDCU_INFO_VERSION       0
#define RDCU_INFO_STATE         2
#define RDCU_INFO_FIRSTDRIVE    3
#define RDCU_INFO_CONTRACT      4
#define RDCU_INFO_OPTS          8
#define RDCU_INFO_OWN           12
#define RDCU_INFO_CORECOMMIT    16
#define RDCU_INFO_CLASSCOMMIT   36
#define RDCU_INFO_BUILD         56
#define RDCU_INFO_HCSERVED      88
#define RDCU_INFO_HCLEFT        89
#define RDCU_INFO_DEVICES       90
#define RDCU_INFO_DISKS         91
#define RDCU_INFO_UNITS         92
#define RDCU_INFO_KEYBOARDS     93
#define RDCU_INFO_POINTERS      94
#define RDCU_INFO_POOLFREE      96
#define RDCU_INFO_UPTIME        100
#define RDCU_INFO_BYTES01       104     /* the structure of interface 0.1 */
#define RDCU_INFO_CDDRIVES      104     /* interface 0.2 */
#define RDCU_INFO_BYTES         108

struct rdcu_info {
    unsigned short version;             /* +0   the interface's version, the major in the high byte */
    unsigned char state;                /* +2   RDCU_ST_, as the public block has it */
    unsigned char first_drive;          /* +3   the first unit's drive, 0 for A: */
    unsigned long contract;             /* +4   rdc-usb-core's contract version, the major in the high word */
    unsigned long opts;                 /* +8   the switches given, WINUSB's OPT_ bits */
    unsigned long own;                  /* +12  this repository's own switches, RDCU_SW_ */
    unsigned char core_commit[20];      /* +16  the commit of src/dos/core.commit, its SHA-1's bytes */
    unsigned char class_commit[20];     /* +36  the commit of src/dos/class.commit */
    char build[32];                     /* +56  the driver's version and build, zero-ended; a draft (question 118) */
    unsigned char hc_served;            /* +88  controllers started and running */
    unsigned char hc_left;              /* +89  controllers the core found that do not run */
    unsigned char devices;              /* +90  USB devices present, hubs included */
    unsigned char disks;                /* +91  disks registered with the block layer */
    unsigned char units;                /* +92  units DOS was given (drive letters) */
    unsigned char keyboards;            /* +93  USB keyboards */
    unsigned char pointers;             /* +94  USB mice, tablets and touchpads */
    unsigned char rsv0;                 /* +95  0 */
    unsigned long pool_free;            /* +96  the heap's bytes free */
    unsigned long uptime_ms;            /* +100 milliseconds since the image's start */
    /* interface 0.2 (record 0011, question 177) */
    unsigned char cd_drives;            /* +104 CD units up to the highest in use (WINUSB's ncd) */
    unsigned char rsv1[3];              /* +105 0 */
};

/* RDCU_FN_CDREQ: buf a DOS request header, at least this long */
#define RDCU_CDREQ_MIN          13

/* ---- interface 0.3: the DOS tool's functions (record 0007, section 12) ----

   An array (RDCU_FN_USBTREE, RDCU_FN_HCS, RDCU_FN_DISKS, RDCU_FN_UNITS) is
   answered whole or not at all: where buflen is short of the whole, RDCU_E_SMALL
   with nothing written and retlen the bytes needed (RDCU_FN_UNITS: packed as on
   success; question 221). A single structure
   (RDCU_FN_INFO, RDCU_FN_INPUT, RDCU_FN_BIOSMAP) is written up to buflen, as
   section 3.5 has it. Every structure below is packed: its offsets are the
   interface's, the same for a 16-bit and a 32-bit compiler. */
#pragma pack(push, 1)

/* the ids of the tree's nodes: a device's is its index in the driver's device
   table plus 1; a controller's and an empty port's, these bits and their place */
#define RDCU_ID_HC              0x4000  /* | the controller's index, as RDCU_FN_HCS's node */
#define RDCU_ID_PORT            0x8000  /* | the node's place in the answer */

/* RDCU_FN_USBTREE: WINUSB's struct winusbnode (its winapi.h 626-654), whose
   fields compile to 156 bytes under its pack(1), not the 160 its comment says
   (question 223) */
#define RDCU_UN_HC              1
#define RDCU_UN_DEV             2
#define RDCU_UN_PORT            3
#define RDCU_UD_NONE            0       /* the device kinds, WINUSB's values */
#define RDCU_UD_HUB             1
#define RDCU_UD_KBD             2
#define RDCU_UD_MOUSE           3
#define RDCU_UD_BOT             4
#define RDCU_UD_UAS             5
#define RDCU_UD_HIDOTHER        6
#define RDCU_UD_AUDIO           7
#define RDCU_UD_MIDI            8
#define RDCU_UD_TABLET          9
#define RDCU_UD_VIDEO           10
#define RDCU_HCT_UHCI           1       /* the controller types, WINUSB's values */
#define RDCU_HCT_OHCI           2
#define RDCU_HCT_EHCI           3
#define RDCU_HCT_XHCI           4
#define RDCU_PS_CONNECT         0x00000001      /* portstatus, WINUSB's bits */
#define RDCU_PS_ENABLE          0x00000002
#define RDCU_PS_POWER           0x00000008
#define RDCU_PS_OVERCURRENT     0x00000010
#define RDCU_PS_COMPANION       0x00000080
#define RDCU_PS_SAFE            0x00800000      /* stopped by RDCU_FN_USBEJECT: safe to remove */
#define RDCU_PS_STATE_SHIFT     24              /* bits 24 to 30: RDCU_PST_ */
#define RDCU_PST_EMPTY          0
#define RDCU_PST_CONNECTING     1
#define RDCU_PST_ACTIVE         2
#define RDCU_PST_COMPANION      4
#define RDCU_NODE_TYPE          0
#define RDCU_NODE_DEPTH         1
#define RDCU_NODE_SPEED         2
#define RDCU_NODE_PORT          3
#define RDCU_NODE_ID            4
#define RDCU_NODE_PARENT        6
#define RDCU_NODE_VID           8
#define RDCU_NODE_PID           10
#define RDCU_NODE_BCD           12
#define RDCU_NODE_BCDUSB        14
#define RDCU_NODE_CLS           16
#define RDCU_NODE_NPORTS        20
#define RDCU_NODE_DRIVER        21
#define RDCU_NODE_HCTYPE        22
#define RDCU_NODE_CONFIG        23
#define RDCU_NODE_MAXPOWER      24
#define RDCU_NODE_IFACES        26
#define RDCU_NODE_PORTSTATUS    28
#define RDCU_NODE_PCILOC        40
#define RDCU_NODE_MMIO          44
#define RDCU_NODE_IRQ           48
#define RDCU_NODE_LUNS          49
#define RDCU_NODE_LETTERS       52
#define RDCU_NODE_MANUF         60
#define RDCU_NODE_PRODUCT       92
#define RDCU_NODE_SERIAL        132
#define RDCU_NODE_BYTES         156

struct rdcu_usbnode {
    unsigned char type;                 /* +0   RDCU_UN_ */
    unsigned char depth;                /* +1   0 a controller, 1 its root ports */
    unsigned char speed;                /* +2   0 low, 1 full, 2 high, 3 super, 4 super+ */
    unsigned char port;                 /* +3   the port on the parent, from 1 */
    unsigned short id;                  /* +4   RDCU_ID_, or a device's index plus 1 */
    unsigned short parent;              /* +6   the parent's id */
    unsigned short vid, pid, bcd, bcdusb;   /* +8   a device's, or a controller's PCI ids */
    unsigned char cls, sub, proto, addr;    /* +16 */
    unsigned char nports;               /* +20  a hub's or a controller's ports */
    unsigned char driver;               /* +21  RDCU_UD_ */
    unsigned char hctype;               /* +22  RDCU_HCT_ */
    unsigned char config;               /* +23  the configuration's value */
    unsigned short maxpower;            /* +24  mA */
    unsigned short iface_count;         /* +26 */
    unsigned long portstatus;           /* +28  RDCU_PS_, the state in bits 24 to 30 */
    unsigned long errors;               /* +32  0: not kept */
    unsigned long xfers;                /* +36  0: not kept */
    unsigned long pciloc;               /* +40  a controller: bus << 8 | device << 3 | function */
    unsigned long mmio;                 /* +44  a controller: its memory registers, or its I/O base */
    unsigned char irq;                  /* +48  a controller's interrupt line, FFh none */
    unsigned char luns;                 /* +49  a storage device's logical units */
    unsigned char slot;                 /* +50  0: not given */
    unsigned char rsv;                  /* +51  0 */
    char letters[8];                    /* +52  the drive letters, zero-ended where fewer than 8 */
    char manuf[32];                     /* +60  the strings, zero-ended */
    char product[40];                   /* +92 */
    char serial[24];                    /* +132 */
};

/* RDCU_FN_USBDESC: the device descriptor, the configuration and the BOS, each
   after a 16-bit length (WINUSB's blob); the BOS's length 0, not read */

/* RDCU_FN_HCS: written new (question 116); every function of class 0C03h,
   interface 00h, 10h, 20h or 30h, on PCI, served or not; from interface 0.5 a
   controller this driver leaves is listed, with why (record 0008, section 10.9) */
#define RDCU_HC_SERVED          0       /* running */
#define RDCU_HC_SWITCH          1       /* left by a switch */
#define RDCU_HC_OTHER           2       /* legacy other-driver state, reserved by the DOS driver (record 0008) */
#define RDCU_HC_BIOS            3       /* left to the BIOS (record 0002, section 4.12) */
#define RDCU_HC_ABOVE4G         4       /* registers above 4 GB, not served (record 0002, section 4.7) */
#define RDCU_HC_FAILED          5       /* its start failed, or a fatal error stopped it */
#define RDCU_HC_KEPTOFF         6       /* kept off: its stop not proven (sections 4.13, 4.18) */
#define RDCU_HC_NOTTAKEN        7       /* found, not taken by the core (no usable registers) */
#define RDCU_HC_STOPPED         8       /* taken and stopped (an APM suspend) */
#define RDCU_HC_TYPE            0
#define RDCU_HC_STATE           1
#define RDCU_HC_IRQ             2
#define RDCU_HC_EHCI            3
#define RDCU_HC_PCILOC          4
#define RDCU_HC_VID             6
#define RDCU_HC_DID             8
#define RDCU_HC_PORTS           10
#define RDCU_HC_NODE            11
#define RDCU_HC_BASE            12
#define RDCU_HC_BASEHI          16
#define RDCU_HC_WHY             20
#define RDCU_HC_BYTES           32
#define RDCU_HCW_TAKEN          0       /* not left by this driver (interface 0.4 and before: always 0) */
#define RDCU_HCW_NOHC           1       /* /NOHC: names it, or its group's EHCI */
#define RDCU_HCW_NOTHC          2       /* /HC: given, names nothing of its group */
#define RDCU_HCW_WINUSB         3       /* reserved, formerly the WINUSB reason (record 0007) */
#define RDCU_HCW_BADSW          4       /* a list of /HC or /NOHC that cannot be read: every controller left */
#define RDCU_HCW_NOMSC          5       /* /NOMSC: the BIOS names it, or a controller of its group, for a USB disk */
#define RDCU_HCW_TYPESW         6       /* its type's switch, /NOUHCI to /NOXHCI, by the entry's type */
#define RDCU_HCW_BOOTDISK       8       /* the disk DOS started from, not read through the BIOS: its controller left by EDD 3.0 */
#define RDCU_HC_MAX             16      /* entries answered at most */

struct rdcu_hc {
    unsigned char type;                 /* +0   RDCU_HCT_ */
    unsigned char state;                /* +1   RDCU_HC_ */
    unsigned char irq;                  /* +2   its interrupt line as configuration space has it, FFh none */
    unsigned char ehci;                 /* +3   a companion's EHCI, its entry here; FFh none */
    unsigned short pciloc;              /* +4   bus << 8 | device << 3 | function */
    unsigned short vid, did;            /* +6 */
    unsigned char ports;                /* +10  root ports, 0 where not taken */
    unsigned char node;                 /* +11  RDCU_FN_USBTREE's node RDCU_ID_HC | node; FFh none */
    unsigned long base;                 /* +12  its first register BAR as read, the low half */
    unsigned long base_hi;              /* +16  the high half of a 64-bit BAR */
    unsigned char why;                  /* +20  RDCU_HCW_: with RDCU_HC_SWITCH or RDCU_HC_OTHER, which */
    unsigned char rsv[11];              /* +21  0 */
};

/* RDCU_FN_INPUT: written new (question 116) */
#define RDCU_IN_KBD             0x01    /* a device's kinds */
#define RDCU_IN_MOUSE           0x02
#define RDCU_IN_TABLET          0x04
#define RDCU_INF_NOHID          0x0001  /* the flags: /NOHID given */
#define RDCU_INF_NOKBC          0x0002  /* /NOKBC given */
#define RDCU_INF_WHEEL          0x0004  /* an INT 33h client or the wheel helper takes the wheel */
#define RDCU_INF_WINMBOX        0x0008  /* the Windows mouse driver reads the mailbox */
#define RDCU_INF_AUXBIOS        0x0010  /* a DOS mouse driver has the BIOS's pointing device */
#define RDCU_INF_MBOX           0x0020  /* the INT 33h provider reads the mailbox */
#define RDCU_IN_KEYBOARDS       0
#define RDCU_IN_POINTERS        1
#define RDCU_IN_NDEV            2
#define RDCU_IN_LOCKS           3
#define RDCU_IN_SPEED           4
#define RDCU_IN_FLAGS           6
#define RDCU_IN_MFLAGS          8
#define RDCU_IN_WHEELW          10
#define RDCU_IN_DEV             12
#define RDCU_IN_MAXDEV          8
#define RDCU_IN_BYTES           48

struct rdcu_input {
    unsigned char keyboards;            /* +0   the HID core's counts */
    unsigned char pointers;             /* +1   mice, tablets and touchpads */
    unsigned char ndev;                 /* +2   entries of dev[] */
    unsigned char locks;                /* +3   the lock keys, as the BIOS keeps them (40:17h bits 4 to 6) */
    unsigned short speed;               /* +4   the pointer speed, percent */
    unsigned short flags;               /* +6   RDCU_INF_ */
    unsigned short mflags;              /* +8   the mouse block's flags word as it is */
    unsigned short wheel;               /* +10  the mouse block's wheel word as it is */
    struct {
        unsigned short id;              /*      the device's id in the tree */
        unsigned char kinds;            /*      RDCU_IN_ */
        unsigned char rsv;
    } dev[8];                           /* +12  the keyboards, mice and tablets present */
    unsigned long rsv;                  /* +44  0 */
};

/* RDCU_FN_DISKS: WINUSB's struct windiskinfo (its winapi.h 539-555), 106 bytes */
#define RDCU_DISK_INDEX         0
#define RDCU_DISK_KIND          1
#define RDCU_DISK_PRESENT       2
#define RDCU_DISK_SHARED        3
#define RDCU_DISK_SECLO         4
#define RDCU_DISK_SECHI         8
#define RDCU_DISK_SSIZE         12
#define RDCU_DISK_MODEL         32
#define RDCU_DISK_SERIAL        73
#define RDCU_DISK_LETTERS       94
#define RDCU_DISK_USBDEV        104
#define RDCU_DISK_BYTES         106

struct rdcu_diskinfo {
    unsigned char index;                /* +0   the disk's index, RDCU_FN_RAWREAD's arg0 */
    unsigned char kind;                 /* +1   2 NVMe, 3 USB */
    unsigned char present;              /* +2   a medium is there */
    unsigned char shared;               /* +3   BIOS disk 80h + shared - 1 is this disk; 0 none */
    unsigned long sectors_lo;           /* +4   the device's sectors */
    unsigned long sectors_hi;           /* +8 */
    unsigned long ssize;                /* +12  the device's sector size */
    unsigned long key;                  /* +16 */
    unsigned long reads, writes, errors;    /* +20 */
    char model[41];                     /* +32 */
    char serial[21];                    /* +73 */
    char letters[10];                   /* +94  zero-ended */
    unsigned short usbdev;              /* +104 the USB device's id in the tree */
};

/* RDCU_FN_UNITS: WINUSB's struct winunit (its winapi.h 43-59), 64 bytes, the
   units DOS was given, from the first drive */
#define RDCU_UNIT_TYPE          0
#define RDCU_UNIT_STATE         1
#define RDCU_UNIT_DISK          2
#define RDCU_UNIT_PART          3
#define RDCU_UNIT_LBA           12
#define RDCU_UNIT_SECTORS       16
#define RDCU_UNIT_BPB           28
#define RDCU_UNIT_LABEL         53
#define RDCU_UNIT_BYTES         64
/* a unit's type and state, WINUSB's values (its winapi.h 33-41) */
#define RDCU_UT_NONE            0
#define RDCU_UT_FIXED           1
#define RDCU_UT_SLOT            2
#define RDCU_US_PRESENT         0x01
#define RDCU_US_CHANGED         0x02
#define RDCU_US_WPROT           0x04
#define RDCU_US_EJECTED         0x08
#define RDCU_US_FOREIGN         0x10    /* a file system DOS cannot mount: a small empty read-only volume */
#define RDCU_US_TAKEN           0x20    /* the slot's drive letter went to another driver */

struct rdcu_unit {
    unsigned char type, state, disk, part;  /* +0 */
    unsigned long key, key2;            /* +4 */
    unsigned long lba, sectors;         /* +12  512-byte sectors */
    unsigned long serial;               /* +20 */
    unsigned char media, ptype, gen, lba_hi;    /* +24 */
    unsigned char bpb[25];              /* +28 */
    unsigned char label[11];            /* +53 */
};

/* RDCU_FN_BIOSMAP: WINUSB's struct winbiosmap (its winapi.h 439-443), 72 bytes,
   and from 0.3 the DOS drives DOS mounted from each BIOS disk (record 0012,
   question 190) */
#define RDCU_BM_DISK            0
#define RDCU_BM_SECTORS         8
#define RDCU_BM_SECTORSHI       40
#define RDCU_BM_BYTES02         72      /* the structure before 0.3 */
#define RDCU_BM_DRIVES          72
#define RDCU_BM_FLAGS           104
#define RDCU_BM_BYTES           108
#define RDCU_BM_KNOWN           0x0001  /* the flags: the masks are known (a whole inventory, MS-DOS) */

struct rdcu_biosmap {
    unsigned char disk[8];              /* +0   BIOS disk 80h + k is this driver's disk disk[k] - 1; 0 none */
    unsigned long sectors[8];           /* +8   its 512-byte sectors, the low half */
    unsigned long sectorshi[8];         /* +40 */
    unsigned long drives[8];            /* +72  bit n: DOS drive n (A: 0) mounted from BIOS disk 80h + k */
    unsigned short flags;               /* +104 RDCU_BM_ */
    unsigned short rsv;                 /* +106 0 */
};

/* ---- sound (record 0035, sections 2 and 3; questions 831, 832 and 836) ---- */

/* RDCU_FN_AUD_OPEN's ring (section 3): WINUSB's 32-byte header (struct winring,
   its winapi.h 644-652) and the data after it, in conventional memory; the magic
   is this repository's RDRG (record 0001, section 5.2), not WINUSB's. The
   program writes wr (playback) or rd (recording) and the data; the driver the
   other counter, pos and flags. Each counter is a 32-bit count without end,
   taken modulo size. */
#define RDCU_RING_MAGIC         0x47524452      /* the bytes R D R G in memory order */
#define RDCU_RF_UNDERRUN        0x0001          /* the flags, WINUSB's bits */
#define RDCU_RF_OVERRUN         0x0002
#define RDCU_RF_GONE            0x0004          /* the device removed */
#define RDCU_RING_SIZE          4
#define RDCU_RING_WR            8
#define RDCU_RING_RD            12
#define RDCU_RING_POS           16
#define RDCU_RING_FLAGS         20
#define RDCU_RING_RSV           24
#define RDCU_RING_BYTES         32

struct rdcu_ring {
    unsigned long magic;                /* +0   RDCU_RING_MAGIC */
    unsigned long size;                 /* +4   data bytes, a multiple of the frame */
    unsigned long wr;                   /* +8   the producer: bytes written */
    unsigned long rd;                   /* +12  the consumer: bytes taken */
    unsigned long pos;                  /* +16  playback: bytes heard; capture: bytes recorded */
    unsigned long flags;                /* +20  RDCU_RF_ */
    unsigned long rsv[2];               /* +24  the program writes 0; the driver's: in a playback
                                           ring rsv[0] is the bytes the device has taken, which
                                           lead pos by what is on its way */
};

/* RDCU_FN_AUD_DEVS: WINUSB's struct winauddev (its winapi.h 695-707), 64 bytes */
#define RDCU_AC_OUT             0x01    /* the device's caps, WINUSB's WINAC_ bits; OUT and IN are the directions too */
#define RDCU_AC_IN              0x02
#define RDCU_AC_MIDI            0x04    /* MIDI output (USB MIDI) */
#define RDCU_AC_SYNTH           0x08    /* the built-in synthesizer on this device */
#define RDCU_AC_MIDIIN          0x10    /* MIDI input (USB MIDI) */
#define RDCU_AS_NONE            0       /* the input sources, WINUSB's AS_ bits */
#define RDCU_AC_START           1       /* RDCU_FN_AUD_CTL's controls, WINUSB's AC_ values */
#define RDCU_AC_PAUSE           2
#define RDCU_AC_RESET           3       /* stop and forget queued data */
#define RDCU_AC_CLOSE           4
#define RDCU_AC_VOLUME          5       /* stream volume: left | right << 16 */
#define RDCU_AS_MIC             0x01    /* the input sources, WINUSB's AS_ bits */
#define RDCU_AS_LINE            0x02
#define RDCU_AS_CD              0x04
#define RDCU_AS_AUX             0x08
#define RDCU_AS_MIX             0x10
/* the mixer's controls (record 0035, sections 2 and 5): RDCU_FN_AUD_MIX's arg1, WINUSB's MX_
   values; a volume is left | right << 16, 0 to 65535; bit 31 of arg1 sets the control.
   RDCU_FN_AUD_VOLS's arg0; a device's type, WINUSB's */
#define RDCU_MX_INGAIN          3       /* the recording level */
#define RDCU_MX_SRC             0x100   /* the recording source (RDCU_AS_*) */
#define RDCU_MX_MUTE            0x101   /* the master mute, 0 or 1 */
#define RDCU_AUD_SET            0x80000000      /* RDCU_FN_AUD_MIX: bit 31 of arg1 sets the control */
#define RDCU_AUDT_HDA           1       /* struct rdcu_auddev's type */
#define RDCU_AUDT_AC97          2
#define RDCU_AUDT_USB           3
#define RDCU_AUDDEV_ID          0
#define RDCU_AUDDEV_TYPE        1
#define RDCU_AUDDEV_CAPS        2
#define RDCU_AUDDEV_INSRCS      3
#define RDCU_AUDDEV_RATE        4
#define RDCU_AUDDEV_VID         8
#define RDCU_AUDDEV_PID         10
#define RDCU_AUDDEV_INSRC       12
#define RDCU_AUDDEV_HWVOL       13
#define RDCU_AUDDEV_GONE        14
#define RDCU_AUDDEV_NAME        16
#define RDCU_AUDDEV_BYTES       64

struct rdcu_auddev {
    unsigned char id;                   /* +0   the device's sound engine number */
    unsigned char type;                 /* +1   WINUSB's: 1 HDA, 2 AC'97, 3 USB; here always 3 */
    unsigned char caps;                 /* +2   RDCU_AC_ */
    unsigned char insrcs;               /* +3   the recording sources offered, RDCU_AS_ */
    unsigned long rate;                 /* +4   the hardware sample rate */
    unsigned short vid, pid;            /* +8, +10 */
    unsigned char insrc;                /* +12  the source in use, RDCU_AS_ */
    unsigned char hwvol;                /* +13  the device has hardware volume */
    unsigned char gone;                 /* +14  the device removed */
    unsigned char rsv;                  /* +15  0 */
    char name[48];                      /* +16  zero-ended */
};

/* a volume control's place in vol[], WINUSB's MX_ order, left | right << 16 */
#define RDCU_MX_MASTER          0
#define RDCU_MX_WAVE            1
#define RDCU_MX_SYNTH           2
#define RDCU_MX_INPUT           3
#define RDCU_MX_CD              4
#define RDCU_MX_LINE            5
#define RDCU_MX_COUNT           6

/* RDCU_FN_AUD_VOLS: WINUSB's struct winvolrec (its winapi.h 681-687), 32 bytes,
   the saved mixer settings of one device, keyed by a CRC of its ids and name */
#define RDCU_VOLREC_KEY         0
#define RDCU_VOLREC_VOL         4
#define RDCU_VOLREC_INSRC       28
#define RDCU_VOLREC_MUTE        29
#define RDCU_VOLREC_BYTES       32

struct rdcu_volrec {
    unsigned long key;                  /* +0   a CRC of the device's name and ids */
    unsigned long vol[6];               /* +4   master, wave, synth, input gain, cd, line; each left | right << 16 */
    unsigned char insrc;                /* +28  the recording source, RDCU_AS_; 0 none */
    unsigned char mute;                 /* +29  the master mute, 0 or 1 */
    unsigned char rsv[2];               /* +30  0 */
};

/* ---- cameras (record 0036, section 2; question 838) ---- */

/* RDCU_FN_CAM_DEVS: WINUSB's struct wincamdev (its winapi.h 747-754), whose
   fields compile to 70 bytes under its pack(1), not the 72 its comment says */
#define RDCU_CAMDEV_ID          0
#define RDCU_CAMDEV_NMODES      1
#define RDCU_CAMDEV_GONE        2
#define RDCU_CAMDEV_ACTIVE      3
#define RDCU_CAMDEV_USBDEV      4
#define RDCU_CAMDEV_NAME        6
#define RDCU_CAMDEV_BYTES       70

struct rdcu_camdev {
    unsigned char id;                   /* +0   the camera's id in the tree */
    unsigned char nmodes;               /* +1   modes of struct rdcu_cammode */
    unsigned char gone;                 /* +2   the camera removed */
    unsigned char active;               /* +3   streaming: the mode plus 1; 0 not */
    unsigned short usbdev;              /* +4   the USB device's id in the tree */
    char name[64];                      /* +6   "<manufacturer> <product>", zero-ended */
};
typedef char rdcu_camdev_size[sizeof(struct rdcu_camdev) == 70 &&
                             RDCU_CAMDEV_BYTES == 70 ? 1 : -1];

/* RDCU_FN_CAM_MODES: WINUSB's struct wincammode (its winapi.h 756-761), 16 bytes */
#define RDCU_CAM_YUY2           1       /* the type, WINUSB's CAM_ values */
#define RDCU_CAM_MJPEG          2
#define RDCU_CAM_NV12           3
#define RDCU_CAMMODE_FMT        0
#define RDCU_CAMMODE_FRAME      1
#define RDCU_CAMMODE_TYPE       2
#define RDCU_CAMMODE_W          4
#define RDCU_CAMMODE_H          6
#define RDCU_CAMMODE_INTERVAL   8
#define RDCU_CAMMODE_MAXSIZE    12
#define RDCU_CAMMODE_BYTES      16

struct rdcu_cammode {
    unsigned char fmt;                  /* +0   the format's index */
    unsigned char frame;                /* +1   the frame's index */
    unsigned char type;                 /* +2   RDCU_CAM_ */
    unsigned char rsv;                  /* +3   0 */
    unsigned short w, h;                /* +4   the picture's size */
    unsigned long interval;             /* +8   100 ns units */
    unsigned long maxsize;              /* +12  a frame's bytes; 0: too large for the driver */
};

/* RDCU_FN_CAM_FRAME: WINUSB's struct winframe (its winapi.h 763-768), 16 bytes,
   in front of the frame's data */
#define RDCU_FRAME_SEQ          0
#define RDCU_FRAME_SIZE         4
#define RDCU_FRAME_W            8
#define RDCU_FRAME_H            10
#define RDCU_FRAME_TYPE         12
#define RDCU_FRAME_BYTES        16

struct rdcu_frame {
    unsigned long seq;                  /* +0   the frame's sequence */
    unsigned long size;                 /* +4   the data's bytes */
    unsigned short w, h;                /* +8   the picture's size */
    unsigned char type;                 /* +12  RDCU_CAM_ */
    unsigned char rsv[3];               /* +13  0 */
};

/* ---- interface 0.7: RDCU_FN_TBTREE (record 0034, section 7.1) ----

   WINUSB's struct wintbnode (its winapi.h 584-606), 64 bytes, its kinds, flags
   and values kept: for each host interface the driver serves, its host node
   first, then what its connection manager holds: under the software connection
   manager each router with its adapters and the tunnels to it, under the
   firmware's the devices it reports. An array, answered whole or not at all;
   RDCU_E_NODEV where no host interface is served. A field a node's kind uses
   whose value the connection manager does not know is all ones (FFh, FFFFh,
   FFFFFFFFh), never 0, which is a value; a field the kind does not use is 0, as
   WINUSB leaves it. The host node's byte at +16 (tunnel, which a host does not
   use) says how much of the view follows it (RDCU_TV_). src/common/rdcutbn.c
   writes the nodes from rdc-usb-core's view (RdcuTbtView), its table of the
   fields in its head comment. */
#define RDCU_TN_HOST            1       /* bw_up: the host interface's version; bw_down: under the firmware's connection manager its security level */
#define RDCU_TN_ROUTER          2       /* nhops: its highest adapter number; port: its parent's adapter it hangs on */
#define RDCU_TN_ADAPTER         3       /* tunnel: RDCU_TT_; a lane's src its state (RDCU_LS_), dst the router at its other end */
#define RDCU_TN_TUNNEL          4       /* tunnel: RDCU_TT_; src and dst its adapters; port the near router's depth */
#define RDCU_TN_ICMDEV          5       /* a device the firmware's connection manager reports; bw_up, bw_down its UUID's first two words (all ones: not known) */
#define RDCU_TNF_USB4           0x01
#define RDCU_TNF_ACTIVE         0x02    /* host: a connection manager runs; router: approved; adapter: used by a tunnel; tunnel: up */
#define RDCU_TNF_FIRMWARE       0x04    /* a tunnel found built at the start; a device approved before the system started */
#define RDCU_TNF_APPROVED       0x08
#define RDCU_TNF_TBT            0x40    /* a router: a Thunderbolt router, by its generation (not WINUSB's) */
#define RDCU_TNF_MODESHIFT      4       /* the host: bits 5:4 its connection manager, RDCU_TM_ */
#define RDCU_TNF_MODEMASK       0x30
#define RDCU_TM_NONE            0
#define RDCU_TM_SOFTWARE        1
#define RDCU_TM_FIRMWARE        2
#define RDCU_TT_LANE            0       /* an adapter's or a tunnel's kind, WINUSB's values */
#define RDCU_TT_PCIE            1
#define RDCU_TT_USB3            2
#define RDCU_TT_DP              14
#define RDCU_LS_DISABLED        0       /* a lane adapter's state: LANE_ADP_CS_1 bits 29:26 (USB4 specification, section 8.2.2.3) */
#define RDCU_LS_TRAINING        1
#define RDCU_LS_CL0             2
#define RDCU_LS_CLD             7
#define RDCU_TV_WHOLE           0       /* the host node's +16: the view follows whole */
#define RDCU_TV_BUSY            1       /* its connection manager was in a pass: the host alone; ask again */
#define RDCU_TV_NOTBUILT        2       /* the driver was built without the view: the host alone */
#define RDCU_TV_NOHANDLE        3       /* no connection manager made for it (failed, stopped, or not yet): the host alone */
#define RDCU_TV_SHORT           4       /* the view ended early: the nodes given follow */
#define RDCU_TV_NOROOM          5       /* no memory for the view: the host alone */
#define RDCU_TV_BADVIEW         6       /* a view the driver could not read (another version): the host alone */
#define RDCU_TN_NONE8           0xFF    /* a field not known */
#define RDCU_TN_NONE16          0xFFFF
#define RDCU_TN_NONE32          0xFFFFFFFF
#define RDCU_TNO_TYPE           0
#define RDCU_TNO_DEPTH          1
#define RDCU_TNO_PORT           2
#define RDCU_TNO_FLAGS          3
#define RDCU_TNO_VENDOR         4
#define RDCU_TNO_DEVICE         6
#define RDCU_TNO_ROUTELO        8
#define RDCU_TNO_ROUTEHI        12
#define RDCU_TNO_TUNNEL         16
#define RDCU_TNO_SRC            17
#define RDCU_TNO_DST            18
#define RDCU_TNO_NHOPS          19
#define RDCU_TNO_BWUP           20
#define RDCU_TNO_BWDOWN         24
#define RDCU_TNO_NAME           28
#define RDCU_TNO_BYTES          64

struct rdcu_tbnode {
    unsigned char type;                 /* +0   RDCU_TN_ */
    unsigned char depth;                /* +1 */
    unsigned char port;                 /* +2 */
    unsigned char flags;                /* +3   RDCU_TNF_ */
    unsigned short vendor, device;      /* +4 */
    unsigned long route_lo, route_hi;   /* +8   the host: route_lo its location, bus << 8 | device << 3 | function */
    unsigned char tunnel, src, dst, nhops;  /* +16  the host: tunnel its view's state, RDCU_TV_ */
    unsigned long bw_up, bw_down;       /* +20  Mb/s for a tunnel */
    char name[36];                      /* +28  zero-ended */
};

/* The packed structures of the native generic USB calls.
   Check offsets when the caller has provided offsetof. */
#define RDCU_USBIDENT_GENERATION        0
#define RDCU_USBIDENT_MAX_TRANSFER      4
#define RDCU_USBIDENT_MAX_CONTROL       8
#define RDCU_USBIDENT_FLAGS             10
#define RDCU_USBIDENT_VID               12
#define RDCU_USBIDENT_PID               14
#define RDCU_USBIDENT_BYTES             16
struct rdcu_usbident {
    unsigned long generation;
    unsigned long max_transfer;
    unsigned short max_control;
    unsigned short flags;
    unsigned short vid;
    unsigned short pid;
};
typedef char rdcu_usbident_size[sizeof(struct rdcu_usbident) == RDCU_USBIDENT_BYTES ? 1 : -1];
#ifdef offsetof
typedef char rdcu_usbident_offsets[
    offsetof(struct rdcu_usbident, generation) == RDCU_USBIDENT_GENERATION &&
    offsetof(struct rdcu_usbident, max_transfer) == RDCU_USBIDENT_MAX_TRANSFER &&
    offsetof(struct rdcu_usbident, max_control) == RDCU_USBIDENT_MAX_CONTROL &&
    offsetof(struct rdcu_usbident, flags) == RDCU_USBIDENT_FLAGS &&
    offsetof(struct rdcu_usbident, vid) == RDCU_USBIDENT_VID &&
    offsetof(struct rdcu_usbident, pid) == RDCU_USBIDENT_PID ? 1 : -1];
#endif

#define RDCU_USBBENCH_BYTES_PER_TRANSFER 0
#define RDCU_USBBENCH_COUNT             4
#define RDCU_USBBENCH_TIMEOUT_MS        8
#define RDCU_USBBENCH_DEPTH             12
#define RDCU_USBBENCH_RESERVED          14
#define RDCU_USBBENCH_BYTES             16
struct rdcu_usbbench {
    unsigned long bytes_per_transfer;
    unsigned long count;
    unsigned long timeout_ms;
    unsigned short depth;
    unsigned short reserved;
};
typedef char rdcu_usbbench_size[sizeof(struct rdcu_usbbench) == RDCU_USBBENCH_BYTES ? 1 : -1];
#ifdef offsetof
typedef char rdcu_usbbench_offsets[
    offsetof(struct rdcu_usbbench, bytes_per_transfer) == RDCU_USBBENCH_BYTES_PER_TRANSFER &&
    offsetof(struct rdcu_usbbench, count) == RDCU_USBBENCH_COUNT &&
    offsetof(struct rdcu_usbbench, timeout_ms) == RDCU_USBBENCH_TIMEOUT_MS &&
    offsetof(struct rdcu_usbbench, depth) == RDCU_USBBENCH_DEPTH &&
    offsetof(struct rdcu_usbbench, reserved) == RDCU_USBBENCH_RESERVED ? 1 : -1];
#endif

#define RDCU_USBBENCH_RESULT_BYTES_MOVED 0
#define RDCU_USBBENCH_RESULT_ELAPSED_MS 4
#define RDCU_USBBENCH_RESULT_COMPLETED  8
#define RDCU_USBBENCH_RESULT_PEAK_ACTIVE 12
#define RDCU_USBBENCH_RESULT_STATUS     14
#define RDCU_USBBENCH_RESULT_BYTES      16
struct rdcu_usbbench_result {
    unsigned long bytes_moved;
    unsigned long elapsed_ms;
    unsigned long completed;
    unsigned short peak_active;
    unsigned short status;
};
typedef char rdcu_usbbench_result_size[sizeof(struct rdcu_usbbench_result) == RDCU_USBBENCH_RESULT_BYTES ? 1 : -1];
#ifdef offsetof
typedef char rdcu_usbbench_result_offsets[
    offsetof(struct rdcu_usbbench_result, bytes_moved) == RDCU_USBBENCH_RESULT_BYTES_MOVED &&
    offsetof(struct rdcu_usbbench_result, elapsed_ms) == RDCU_USBBENCH_RESULT_ELAPSED_MS &&
    offsetof(struct rdcu_usbbench_result, completed) == RDCU_USBBENCH_RESULT_COMPLETED &&
    offsetof(struct rdcu_usbbench_result, peak_active) == RDCU_USBBENCH_RESULT_PEAK_ACTIVE &&
    offsetof(struct rdcu_usbbench_result, status) == RDCU_USBBENCH_RESULT_STATUS ? 1 : -1];
#endif

struct rdcu_serport {
    unsigned char index, com, state, kind;
    unsigned short id, vid, pid, reserved;
    unsigned long rate;
    unsigned short segment, offset;
    char name[12];
};

typedef char rdcu_serport_size[sizeof(struct rdcu_serport) == RDCU_SERPORT_BYTES ? 1 : -1];
#ifdef offsetof
typedef char rdcu_serport_offsets[
    offsetof(struct rdcu_serport, index) == RDCU_SERPORT_INDEX &&
    offsetof(struct rdcu_serport, com) == RDCU_SERPORT_COM &&
    offsetof(struct rdcu_serport, state) == RDCU_SERPORT_STATE &&
    offsetof(struct rdcu_serport, kind) == RDCU_SERPORT_KIND &&
    offsetof(struct rdcu_serport, id) == RDCU_SERPORT_ID &&
    offsetof(struct rdcu_serport, vid) == RDCU_SERPORT_VID &&
    offsetof(struct rdcu_serport, pid) == RDCU_SERPORT_PID &&
    offsetof(struct rdcu_serport, reserved) == RDCU_SERPORT_RESERVED &&
    offsetof(struct rdcu_serport, rate) == RDCU_SERPORT_RATE &&
    offsetof(struct rdcu_serport, segment) == RDCU_SERPORT_SEGMENT &&
    offsetof(struct rdcu_serport, offset) == RDCU_SERPORT_OFFSET &&
    offsetof(struct rdcu_serport, name) == RDCU_SERPORT_NAME ? 1 : -1];
#endif


struct rdcu_serxfer {
    unsigned long token;
    unsigned long baud;
    unsigned char data_bits;
    unsigned char parity;
    unsigned char stop_code;
    unsigned char parity_check;
    unsigned short settings_count;
    unsigned short flow;
    unsigned char xon;
    unsigned char xoff;
    unsigned short xon_lim;
    unsigned short xoff_lim;
    unsigned short root_psp;
    unsigned short tx_off;
    unsigned short tx_seg;
    unsigned short tx_count;
    unsigned short rx_off;
    unsigned short rx_seg;
    unsigned short rx_room;
    unsigned char ack_overrun;
    unsigned char ack_parity;
    unsigned char ack_framing;
    unsigned char ack_break;
    unsigned short flags;
    unsigned short user_rx_capacity;
    unsigned short user_rx_free;
    unsigned char ack_cts;
    unsigned char ack_dsr;
    unsigned char ack_ri_end;
    unsigned char ack_dcd;
    unsigned char manual;
    unsigned char input_rsv;
    unsigned long out_token;
    unsigned char present;
    unsigned char generation;
    unsigned char lifecycle;
    unsigned char modem;
    unsigned char line_events;
    unsigned char modem_deltas;
    unsigned char overrun;
    unsigned char parity_event;
    unsigned char framing;
    unsigned char break_event;
    unsigned char cts;
    unsigned char dsr;
    unsigned char ri_end;
    unsigned char dcd;
    unsigned short tx_taken;
    unsigned short rx_returned;
    unsigned short tx_core;
    unsigned short tx_inflight;
    unsigned short tx_ring;
    unsigned char work;
    unsigned char flow_state;
    unsigned char gates;
    unsigned char out_rsv;
    unsigned short settings_published;
    unsigned short settings_applied;
    unsigned char tx_purge_published;
    unsigned char rx_purge_published;
    unsigned char tx_purge_applied;
    unsigned char rx_purge_applied;
    unsigned char tail_rsv[4];
};
#ifdef offsetof
typedef char rdcu_serxfer_layout[
    sizeof(struct rdcu_serxfer) == RDCU_SERXFER_BYTES &&
    offsetof(struct rdcu_serxfer, token) == RDCU_SERXFER_TOKEN &&
    offsetof(struct rdcu_serxfer, baud) == RDCU_SERXFER_BAUD &&
    offsetof(struct rdcu_serxfer, data_bits) == RDCU_SERXFER_DATA_BITS &&
    offsetof(struct rdcu_serxfer, parity) == RDCU_SERXFER_PARITY &&
    offsetof(struct rdcu_serxfer, stop_code) == RDCU_SERXFER_STOP_CODE &&
    offsetof(struct rdcu_serxfer, parity_check) == RDCU_SERXFER_PARITY_CHECK &&
    offsetof(struct rdcu_serxfer, settings_count) == RDCU_SERXFER_SETTINGS_COUNT &&
    offsetof(struct rdcu_serxfer, flow) == RDCU_SERXFER_FLOW &&
    offsetof(struct rdcu_serxfer, xon) == RDCU_SERXFER_XON &&
    offsetof(struct rdcu_serxfer, xoff) == RDCU_SERXFER_XOFF &&
    offsetof(struct rdcu_serxfer, xon_lim) == RDCU_SERXFER_XON_LIM &&
    offsetof(struct rdcu_serxfer, xoff_lim) == RDCU_SERXFER_XOFF_LIM &&
    offsetof(struct rdcu_serxfer, root_psp) == RDCU_SERXFER_ROOT_PSP &&
    offsetof(struct rdcu_serxfer, tx_off) == RDCU_SERXFER_TX_OFF &&
    offsetof(struct rdcu_serxfer, tx_seg) == RDCU_SERXFER_TX_SEG &&
    offsetof(struct rdcu_serxfer, tx_count) == RDCU_SERXFER_TX_COUNT &&
    offsetof(struct rdcu_serxfer, rx_off) == RDCU_SERXFER_RX_OFF &&
    offsetof(struct rdcu_serxfer, rx_seg) == RDCU_SERXFER_RX_SEG &&
    offsetof(struct rdcu_serxfer, rx_room) == RDCU_SERXFER_RX_ROOM &&
    offsetof(struct rdcu_serxfer, ack_overrun) == RDCU_SERXFER_ACK_OVERRUN &&
    offsetof(struct rdcu_serxfer, ack_parity) == RDCU_SERXFER_ACK_PARITY &&
    offsetof(struct rdcu_serxfer, ack_framing) == RDCU_SERXFER_ACK_FRAMING &&
    offsetof(struct rdcu_serxfer, ack_break) == RDCU_SERXFER_ACK_BREAK &&
    offsetof(struct rdcu_serxfer, flags) == RDCU_SERXFER_FLAGS &&
    offsetof(struct rdcu_serxfer, user_rx_capacity) == RDCU_SERXFER_USER_RX_CAPACITY &&
    offsetof(struct rdcu_serxfer, user_rx_free) == RDCU_SERXFER_USER_RX_FREE &&
    offsetof(struct rdcu_serxfer, ack_cts) == RDCU_SERXFER_ACK_CTS &&
    offsetof(struct rdcu_serxfer, ack_dsr) == RDCU_SERXFER_ACK_DSR &&
    offsetof(struct rdcu_serxfer, ack_ri_end) == RDCU_SERXFER_ACK_RI_END &&
    offsetof(struct rdcu_serxfer, ack_dcd) == RDCU_SERXFER_ACK_DCD &&
    offsetof(struct rdcu_serxfer, manual) == RDCU_SERXFER_MANUAL &&
    offsetof(struct rdcu_serxfer, input_rsv) == RDCU_SERXFER_INPUT_RSV &&
    offsetof(struct rdcu_serxfer, out_token) == RDCU_SERXFER_OUT_TOKEN &&
    offsetof(struct rdcu_serxfer, present) == RDCU_SERXFER_PRESENT &&
    offsetof(struct rdcu_serxfer, generation) == RDCU_SERXFER_GENERATION &&
    offsetof(struct rdcu_serxfer, lifecycle) == RDCU_SERXFER_LIFECYCLE &&
    offsetof(struct rdcu_serxfer, modem) == RDCU_SERXFER_MODEM &&
    offsetof(struct rdcu_serxfer, line_events) == RDCU_SERXFER_LINE_EVENTS &&
    offsetof(struct rdcu_serxfer, modem_deltas) == RDCU_SERXFER_MODEM_DELTAS &&
    offsetof(struct rdcu_serxfer, overrun) == RDCU_SERXFER_OVERRUN &&
    offsetof(struct rdcu_serxfer, parity_event) == RDCU_SERXFER_PARITY_EVENT &&
    offsetof(struct rdcu_serxfer, framing) == RDCU_SERXFER_FRAMING &&
    offsetof(struct rdcu_serxfer, break_event) == RDCU_SERXFER_BREAK_EVENT &&
    offsetof(struct rdcu_serxfer, cts) == RDCU_SERXFER_CTS &&
    offsetof(struct rdcu_serxfer, dsr) == RDCU_SERXFER_DSR &&
    offsetof(struct rdcu_serxfer, ri_end) == RDCU_SERXFER_RI_END &&
    offsetof(struct rdcu_serxfer, dcd) == RDCU_SERXFER_DCD &&
    offsetof(struct rdcu_serxfer, tx_taken) == RDCU_SERXFER_TX_TAKEN &&
    offsetof(struct rdcu_serxfer, rx_returned) == RDCU_SERXFER_RX_RETURNED &&
    offsetof(struct rdcu_serxfer, tx_core) == RDCU_SERXFER_TX_CORE &&
    offsetof(struct rdcu_serxfer, tx_inflight) == RDCU_SERXFER_TX_INFLIGHT &&
    offsetof(struct rdcu_serxfer, tx_ring) == RDCU_SERXFER_TX_RING &&
    offsetof(struct rdcu_serxfer, work) == RDCU_SERXFER_WORK &&
    offsetof(struct rdcu_serxfer, flow_state) == RDCU_SERXFER_FLOW_STATE &&
    offsetof(struct rdcu_serxfer, gates) == RDCU_SERXFER_GATES &&
    offsetof(struct rdcu_serxfer, out_rsv) == RDCU_SERXFER_OUT_RSV &&
    offsetof(struct rdcu_serxfer, settings_published) == RDCU_SERXFER_SETTINGS_PUBLISHED &&
    offsetof(struct rdcu_serxfer, settings_applied) == RDCU_SERXFER_SETTINGS_APPLIED &&
    offsetof(struct rdcu_serxfer, tx_purge_published) == RDCU_SERXFER_TX_PURGE_PUBLISHED &&
    offsetof(struct rdcu_serxfer, rx_purge_published) == RDCU_SERXFER_RX_PURGE_PUBLISHED &&
    offsetof(struct rdcu_serxfer, tx_purge_applied) == RDCU_SERXFER_TX_PURGE_APPLIED &&
    offsetof(struct rdcu_serxfer, rx_purge_applied) == RDCU_SERXFER_RX_PURGE_APPLIED &&
    offsetof(struct rdcu_serxfer, tail_rsv) == RDCU_SERXFER_TAIL_RSV ? 1 : -1];
#endif

#pragma pack(pop)

#endif
