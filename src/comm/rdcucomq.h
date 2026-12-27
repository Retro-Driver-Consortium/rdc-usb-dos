/* rdcucomq.h - the queues, flow control, events and WM_COMMNOTIFY causes of
   the Windows 3.x communications driver (design record 0016, section 5.4).

   Written new in rdc-usb-dos. No Windows header is included and no C runtime
   function is called, so that one file serves the USB ports, the UARTs and
   the printer ports of RDCUCOMM.DRV and is built and run whole by the host
   test (tests/dos-host/comqmodel.c). The values and the two structures are
   Windows 3.1's (WINDOWS.H, WINVER >= 3.0a): the DCB, COMSTAT, CE_*, EV_*,
   CN_* and IE_*, and SETXOFF to CLRDTR. Every field keeps Windows' name, so
   that a DCB or a COMSTAT of Windows' own can be passed or filled without a
   translation; the names of the functions and the rest of the state are this
   module's.

   The rules and where they were read:
   - the receive queue and its counts, the receive filters and events, and
     CE_RXOVER: IBMINT.ASM's DataAvail and LineStat of the Windows 3.1 DDK's
     COMM driver sample (286/COMM);
   - the transmit queue, CE_TXFULL, the CTS, DSR and RLSD holds and their
     time-outs, EV_TXEMPTY, and the XON and XOFF the transmitter obeys:
     IBMCOM.ASM's $SNDCOM, MSRWait and XmitEmpty, and IBMSETUP.ASM's $SETCOM
     (SetCom200's masks and SetCom300 and SetCom400's checks);
   - the three WM_COMMNOTIFY causes and when each may come again:
     IBMSETUP.ASM's $ENANOTIFY, and DataAvail, XmitEmpty and TimerProc in
     IBMINT.ASM;
   - the event word, its edges apart from the lines' states, and cevt and
     cevtGet: IBMINT.ASM's ModemStatus and IntLoop, IBMCOM.ASM's $EVT and
     $EVTGET;
   - the DCB checks: IBMSETUP.ASM's SetCom300 and SetCom400;
   - the stack and the UART's calls are COMDEV.H's and DDAG31.TXT's, the
     Windows 3.1 DDK's "Communications Driver" chapter.
   What WINUSB 1.4-pre's wincomm.c shows and is not carried (design record
   0016, section 5.4): nothing here waits on another call's mark; the DCB's
   three time-outs, PeChar and EofChar are served; and the two directions'
   flow controls are kept apart, so a hold on the output changes nothing of
   what is received.

   The driver owns the device and the clock. It gives each received byte and
   its line status to rdcu_cq_rx; calls rdcu_cq_rec for the application's
   bytes; queues the application's bytes with rdcu_cq_tx and transmits what
   rdcu_cq_take gives it; gives the modem lines to rdcu_cq_modem; calls
   rdcu_cq_tick from its timer; sends the character rdcu_cq_flow gives it;
   follows the DTR and RTS lines in the structure; and posts WM_COMMNOTIFY
   with the bits rdcu_cq_notify gives it. No call waits: a held output gives
   no byte and the byte stays queued, and the DCB's time-outs are reported
   once a hold has lasted them. */
#ifndef RDCUCOMQ_H
#define RDCUCOMQ_H

/* The queue pointers. USER's queues lie outside the driver's segment in a
   16-bit build and need a far pointer; a 32-bit host build, by MSVC 6 or
   Open Watcom, has no far pointer and uses a plain one. The 16-bit driver's
   build may define RDCU_CQ_FAR itself. */
#if !defined(RDCU_CQ_FAR)
#if defined(__WINDOWS__) && !defined(__NT__) && !defined(_WIN32)
#define RDCU_CQ_FAR __far
#else
#define RDCU_CQ_FAR
#endif
#endif
typedef char RDCU_CQ_FAR *rdcu_cq_ptr;

/* The error word (WINDOWS.H). The four line-status bits are also what the
   driver passes to rdcu_cq_rx for a byte. */
#define RDCU_CQ_CE_RXOVER       0x0001  /* the receive queue was full */
#define RDCU_CQ_CE_OVERRUN      0x0002  /* the device lost a byte (overrun) */
#define RDCU_CQ_CE_RXPARITY     0x0004  /* the byte came with a parity error */
#define RDCU_CQ_CE_FRAME        0x0008  /* the byte came with a framing error */
#define RDCU_CQ_CE_BREAK        0x0010  /* a break was seen on the line */
#define RDCU_CQ_CE_CTSTO        0x0020  /* the CTS hold outlasted CtsTimeout */
#define RDCU_CQ_CE_DSRTO        0x0040  /* the DSR hold outlasted DsrTimeout */
#define RDCU_CQ_CE_RLSDTO       0x0080  /* the RLSD hold outlasted RlsTimeout */
#define RDCU_CQ_CE_TXFULL       0x0100  /* the transmit queue was full */
#define RDCU_CQ_CE_MODE         0x8000  /* the request is not supported */

/* The event word (WINDOWS.H). An event is an edge or a moment: EV_CTS and
   EV_DSR are set when the line changes, not while it is low; the holds'
   states are in COMSTAT. */
#define RDCU_CQ_EV_RXCHAR       0x0001  /* a byte was received */
#define RDCU_CQ_EV_RXFLAG       0x0002  /* the byte was EvtChar */
#define RDCU_CQ_EV_TXEMPTY      0x0004  /* the transmit queue became empty */
#define RDCU_CQ_EV_CTS          0x0008  /* CTS changed */
#define RDCU_CQ_EV_DSR          0x0010  /* DSR changed */
#define RDCU_CQ_EV_RLSD         0x0020  /* RLSD changed */
#define RDCU_CQ_EV_BREAK        0x0040  /* a break was seen */
#define RDCU_CQ_EV_ERR          0x0080  /* a line-status error was seen */
#define RDCU_CQ_EV_RING         0x0100
#define RDCU_CQ_EV_RINGTE       0x2000
#define RDCU_CQ_EV_PERR         0x0200  /* a printer error (the printer kind) */

/* The WM_COMMNOTIFY causes (WINDOWS.H), LOWORD(lParam). */
#define RDCU_CQ_CN_RECEIVE      0x0001  /* the receive trigger or a rest */
#define RDCU_CQ_CN_TRANSMIT     0x0002  /* the transmit queue below the trigger */
#define RDCU_CQ_CN_EVENT        0x0004  /* a new event */

/* The DCB checks' answers (WINDOWS.H). */
#define RDCU_CQ_IE_BADID        (-1)
#define RDCU_CQ_IE_OPEN         (-2)
#define RDCU_CQ_IE_NOPEN        (-3)
#define RDCU_CQ_IE_MEMORY       (-4)
#define RDCU_CQ_IE_DEFAULT      (-5)
#define RDCU_CQ_IE_HARDWARE     (-10)
#define RDCU_CQ_IE_BYTESIZE     (-11)
#define RDCU_CQ_IE_BAUDRATE     (-12)

/* Remote and manual XOFF hold bits. */
#define RDCU_CQ_HELD_RX         1
#define RDCU_CQ_HELD_APP        2

/* cextfcn's codes this module answers (WINDOWS.H). */
#define RDCU_CQ_SETXOFF         1
#define RDCU_CQ_SETXON          2
#define RDCU_CQ_SETRTS          3
#define RDCU_CQ_CLRRTS          4
#define RDCU_CQ_SETDTR          5
#define RDCU_CQ_CLRDTR          6

/* The lines rdcu_cq_modem is given and the structure keeps: a set bit is a
   line high. */
#define RDCU_CQ_LINE_CTS        0x01
#define RDCU_CQ_LINE_DSR        0x02
#define RDCU_CQ_LINE_RLSD       0x04

/* A DCB time-out of 0xFFFF is no time-out (COMDEV.H, "Infinite"). */
#define RDCU_CQ_INFINITE        0xFFFF

/* The device-control block (WINDOWS.H), byte-packed as WINDOWS.H declares it
   (under pack(1)), so a DCB of Windows' own can be passed and read in place.
   The WORD members are unsigned short in every build; the flag word stays
   unsigned, which C89 keeps at the target's int width (16 in the 16-bit
   driver, where it is the DCB's WORD of flags). */
#pragma pack(push, 1)
struct rdcu_cq_dcb {
    unsigned char Id;
    unsigned short BaudRate;
    unsigned char ByteSize;
    unsigned char Parity;
    unsigned char StopBits;
    unsigned short RlsTimeout;
    unsigned short CtsTimeout;
    unsigned short DsrTimeout;
    unsigned fBinary : 1;
    unsigned fRtsDisable : 1;
    unsigned fParity : 1;
    unsigned fOutxCtsFlow : 1;
    unsigned fOutxDsrFlow : 1;
    unsigned fDummy : 2;
    unsigned fDtrDisable : 1;
    unsigned fOutX : 1;
    unsigned fInX : 1;
    unsigned fPeChar : 1;
    unsigned fNull : 1;
    unsigned fChEvt : 1;
    unsigned fDtrflow : 1;
    unsigned fRtsflow : 1;
    unsigned fDummy2 : 1;
    char XonChar;
    char XoffChar;
    unsigned short XonLim;
    unsigned short XoffLim;
    char PeChar;
    char EofChar;
    char EvtChar;
    unsigned short TxDelay;
};
#pragma pack(pop)

/* COMSTAT's status byte's bits (WINDOWS.H, WINVER >= 3.0a). */
#define RDCU_CQ_CSTF_CTSHOLD    0x01
#define RDCU_CQ_CSTF_DSRHOLD    0x02
#define RDCU_CQ_CSTF_RLSDHOLD   0x04
#define RDCU_CQ_CSTF_XOFFHOLD   0x08
#define RDCU_CQ_CSTF_XOFFSENT   0x10
#define RDCU_CQ_CSTF_EOF        0x20
#define RDCU_CQ_CSTF_TXIM       0x40

/* stacom's answer (WINDOWS.H, WINVER >= 3.0a): one status byte then the two
   WORD counts, packed as WINDOWS.H packs them, so a COMSTAT of Windows' own
   can be filled in place. C89 has no unsigned char bit-field, so the seven
   holds are the CSTF_* bits of status. */
#pragma pack(push, 1)
struct rdcu_cq_comstat {
    unsigned char status;       /* the CSTF_* holds */
    unsigned short cbInQue;     /* the receive count */
    unsigned short cbOutQue;    /* the transmit count */
};
#pragma pack(pop)

/* One port. The driver allocates it; the fields before the private ones are
   what the driver reads. */
struct rdcu_cq {
    struct rdcu_cq_dcb dcb;         /* the DCB applied by rdcu_cq_setdcb */
    unsigned char dtr;              /* the DTR line the driver must set */
    unsigned char rts;              /* the RTS line the driver must set */
    unsigned err;                   /* the error word, until stacom reads it */
    /* private */
    rdcu_cq_ptr rx;
    rdcu_cq_ptr tx;
    unsigned rxsize, txsize;
    unsigned rxget, rxput, rxcount;
    unsigned txget, txput, txcount;
    unsigned evt, evtmask;
    unsigned rxm, xoff_point;
    unsigned long since[3];
    unsigned char low, hold, timed, drop;
    unsigned char xoff_sent, xoff_char, xoff_held, eof, discard_rx;
    unsigned char txim, tximc, brk;
    unsigned char flow, flowc, xon_owed, xoff_byte;
    unsigned char notify_on, sent, due, posting, idle, external_flow;
    unsigned event_due, event_posting;
    unsigned recv_trig, send_trig;
};

/* USB owns line-event publication and flow outside the USER queues. */
void rdcu_cq_event(struct rdcu_cq *cq, unsigned bits);
void rdcu_cq_tx_commit(struct rdcu_cq *cq, unsigned count);
/* Evaluate the transmit notification against the reported queue count. */
void rdcu_cq_tx_level(struct rdcu_cq *cq, unsigned long count);
/* A pair is queued (1), filtered (0), or has no room (-1). */
int rdcu_cq_rx_pair(struct rdcu_cq *cq, unsigned char byte, unsigned status);

/* All zero: the queues, the DCB and every state. The driver then calls
   rdcu_cq_setque, rdcu_cq_setdcb and rdcu_cq_enable. */
void rdcu_cq_init(struct rdcu_cq *cq);

/* USER's queues ($SETQUE): the buffers and their sizes; both queues are
   emptied. Before the open. Returns 0. */
int rdcu_cq_setque(struct rdcu_cq *cq, rdcu_cq_ptr rx, unsigned rxsize,
                   rdcu_cq_ptr tx, unsigned txsize);

/* The DCB's fields' bounds (SetCom300 and SetCom400): 0, or IE_BAUDRATE,
   IE_BYTESIZE or IE_DEFAULT. */
/* win30_uart selects the Windows 3.0 driver's baud range (SetCom300) in
   both calls. The USB ports take it on Windows 3.0 as the UARTs do. */
int rdcu_cq_dcbcheck(const struct rdcu_cq_dcb *dcb, int win30_uart);

/* The DCB applied ($SETCOM): 0, or an IE_* answer with nothing changed. What
   is queued is kept, as setcom keeps it. now is the clock in ms. */
int rdcu_cq_setdcb(struct rdcu_cq *cq, const struct rdcu_cq_dcb *dcb,
                   unsigned long now, int win30_uart);

/* One byte received, with the line-status bits that came with it (a set
   CE_OVERRUN, CE_RXPARITY, CE_FRAME or CE_BREAK; 0 for a clean byte).
   Returns 1 if the byte was queued, 0 if it was dropped or the queue is
   full. */
int rdcu_cq_rx(struct rdcu_cq *cq, unsigned char b, unsigned err);
/* Report line status when there is no received character. */
void rdcu_cq_rx_status(struct rdcu_cq *cq, unsigned err);

/* One byte for the application (reccom): 1 with *b, 0 if none is ready, -1
   if an error is waiting (rdcu_cq_status answers and clears it). With an
   empty queue, EofChar once EofChar was seen and fBinary is clear. */
int rdcu_cq_rec(struct rdcu_cq *cq, unsigned char *b);

/* Consume queued bytes from an accepted block read. The caller checks
   errors at entry to the block call. Later errors and EOF stay pending. */
unsigned rdcu_cq_read_queued(struct rdcu_cq *cq, rdcu_cq_ptr bytes, unsigned count);

/* One byte for the device (sndcom): 0 on enqueue, or CE_TXFULL if full.
   The error word remains latched for stacom. */
int rdcu_cq_tx(struct rdcu_cq *cq, unsigned char b);

/* The next byte to transmit: 1 with *b, or 0 if the queue is empty or the
   output is held (a break, an XOFF received, or CTS, DSR or RLSD). A byte
   taken is the device's. The immediate byte from rdcu_cq_ctx goes first. */
int rdcu_cq_take(struct rdcu_cq *cq, unsigned char *b);

/* A byte to go before the queue (ctx): 0, or 0x4000 if one is still waiting.
   COMSTAT's fTxim says whether one waits. */
int rdcu_cq_ctx(struct rdcu_cq *cq, unsigned char b);

/* The modem lines now (RDCU_CQ_LINE_* bits; a set bit is high). An edge
   sets EV_CTS, EV_DSR or EV_RLSD; a low line starts or continues a hold. */
void rdcu_cq_modem(struct rdcu_cq *cq, unsigned lines, unsigned long now);
/* changed carries latched transitions, in the same bit positions as lines. */
void rdcu_cq_modem_status(struct rdcu_cq *cq, unsigned lines, unsigned changed,
                         unsigned long now);

/* The timer: a hold that has lasted its DCB time-out is reported (once per
   hold), and bytes that have rested a period may raise CN_RECEIVE. */
void rdcu_cq_tick(struct rdcu_cq *cq, unsigned long now);

/* The WM_COMMNOTIFY causes due, RDCU_CQ_CN_* bits, 0 if none; each is given
   once until it is armed again. The driver posts the message. */
int rdcu_cq_notify(struct rdcu_cq *cq);
int rdcu_cq_notify_begin(struct rdcu_cq *cq);
void rdcu_cq_notify_finish(struct rdcu_cq *cq, int posted);

/* EnableNotification: on 0 turns it off; otherwise the receive and transmit
   triggers, 0xFFFF in either meaning none. Returns 1. */
int rdcu_cq_enable(struct rdcu_cq *cq, int on, unsigned in_trigger,
                   unsigned out_trigger);

/* SetCommEventMask: the events the word keeps from now on. (fChEvt is not
   consulted: the driver sets EV_RXFLAG whenever the kept byte is EvtChar, as
   DataAvail does, and this mask decides what the application sees.) */
void rdcu_cq_cevt(struct rdcu_cq *cq, unsigned mask);

/* Latch printer errors and raise EV_PERR when any are present. */
void rdcu_cq_printer_error(struct rdcu_cq *cq, unsigned errors);

/* GetCommEventMask: the events in mask set now, which are then cleared. */
unsigned rdcu_cq_cevtget(struct rdcu_cq *cq, unsigned mask);

/* GetCommError (stacom): the error word, which is cleared, and the status in
   *cs where cs is not 0. */
unsigned rdcu_cq_status(struct rdcu_cq *cq, struct rdcu_cq_comstat *cs);

/* cextfcn's SETXOFF, SETXON, SETRTS, CLRRTS, SETDTR and CLRDTR: the error
   word, or -1 for a code this module does not answer. */
int rdcu_cq_ext(struct rdcu_cq *cq, int fcn);

/* The XON or XOFF to transmit now (its value, 0 to 255), or -1 if none. It
   is taken: a further call gives the next one. */
int rdcu_cq_flow(struct rdcu_cq *cq);

struct rdcu_cq_rx_flow {
    unsigned char dtr, rts, drop, xoff_sent, xoff_char;
};

/* Close releases backpressure before draining TX. Restore the saved
   throttle on rollback without touching unread bytes or notices. */
void rdcu_cq_rx_drain(struct rdcu_cq *cq,
                      struct rdcu_cq_rx_flow *saved);
void rdcu_cq_rx_restore(struct rdcu_cq *cq,
                        const struct rdcu_cq_rx_flow *saved);

/* cflush: q 1 empties the receive queue and q 0 the transmit queue; the
   error word, not cleared. */
int rdcu_cq_flush(struct rdcu_cq *cq, int q);

/* csetbrk and cclrbrk: on is not 0 for a break. The error word, not
   cleared. */
int rdcu_cq_break(struct rdcu_cq *cq, int on);

/* 1 while the output is held (a break, an XOFF received, or CTS, DSR or
   RLSD), 0 otherwise. */
int rdcu_cq_held(struct rdcu_cq *cq);

#endif
