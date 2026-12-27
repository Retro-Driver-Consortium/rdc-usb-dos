#!/usr/bin/env python3
"""comqalter.py - altered copies of src/comm/rdcucomq.c that tests/dos-host/comqmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0016, section 5.4).
Each alteration undoes one rule of the queues, flow control, events or
notifications; the copy is written into a folder of its own, comqmodel.c is
built with that folder first on the include path and run, and it must fail.
Each alteration's text must occur exactly once in rdcucomq.c.

    python comqalter.py --src rdcucomq.c --work DIR -- <the compile command>

In the compile command, {inc} stands for the altered copy's folder and {exe}
for the program to build.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    ("reject 2 baud on a Windows 3.0 UART",
     "        if (br < 2 || br > 19200)",
     "        if (br < 3 || br > 19200)"),
    ("accept 1 baud on a Windows 3.0 UART",
     "        if (br < 2 || br > 19200)",
     "        if (br < 1 || br > 19200)"),
    ("accept baud above 19200 on a Windows 3.0 UART",
     "        if (br < 2 || br > 19200)",
     "        if (br < 2)"),
    ("reject the upper numeric limit on a Windows 3.0 UART",
     "        if (br < 2 || br > 19200)",
     "        if (br < 2 || br >= 19200)"),
    ("a CTS time-out of 0 still times out",
     "        cq->dcb.CtsTimeout != 0 &&\r\n",
     "        1 &&\r\n"),
    ("a CTS time-out of 0xFFFF times out",
     "        cq->dcb.CtsTimeout != RDCU_CQ_INFINITE &&\r\n",
     "        1 &&\r\n"),
    ("a hold's time-out reported at every tick",
     "        !(cq->timed & RDCU_CQ_LINE_CTS) &&\r\n",
     "        1 &&\r\n"),
    ("the DSR time-out not reported",
     "        cq->err |= RDCU_CQ_CE_DSRTO;\r\n",
     "        ;\r\n"),
    ("the RLSD time-out not reported",
     "        cq->err |= RDCU_CQ_CE_RLSDTO;\r\n",
     "        ;\r\n"),
    ("a CTS time-out alone not holding the output",
     "        return cq->dcb.CtsTimeout != 0 || cq->dcb.fOutxCtsFlow;\r\n",
     "        return cq->dcb.fOutxCtsFlow != 0;\r\n"),
    ("a DSR time-out alone not holding the output",
     "        return cq->dcb.DsrTimeout != 0 || cq->dcb.fOutxDsrFlow;\r\n",
     "        return cq->dcb.fOutxDsrFlow != 0;\r\n"),
    ("an RLSD time-out not holding the output",
     "    return cq->dcb.RlsTimeout != 0;\r\n",
     "    return 0;\r\n"),
    ("the hold's start not kept (the time-out from the clock's zero)",
     "                cq->since[i] = now;\r\n                cq->timed &= (unsigned char)~(1u << i);\r\n",
     "                (void)now;\r\n"
     "                cq->since[i] = 0;\r\n                cq->timed &= (unsigned char)~(1u << i);\r\n"),
    ("the hold mask not looked at by rdcu_cq_held",
     "    return hold_mask(cq) != 0;\r\n",
     "    return 0;\r\n"),
    ("a break not holding the output",
     "    if (cq->brk || cq->xoff_held)\r\n        return 1;\r\n    return hold_mask(cq) != 0;\r\n",
     "    if (cq->xoff_held)\r\n        return 1;\r\n    return hold_mask(cq) != 0;\r\n"),
    ("the events kept past the mask",
     "    cq->evt = (cq->evt | bits) & cq->evtmask;\r\n",
     "    cq->evt = cq->evt | bits;\r\n"),
    ("a new event not due",
     "        cq->due |= RDCU_CQ_CN_EVENT;\r\n",
     "        { }\r\n"),
    ("EV_RXCHAR not set",
     "    rdcu_cq_event(cq, RDCU_CQ_EV_RXCHAR);\r\n",
     "    ;\r\n"),
    ("EV_RXFLAG not set for EvtChar",
     "    if (b == (unsigned char)cq->dcb.EvtChar)\r\n        rdcu_cq_event(cq, RDCU_CQ_EV_RXFLAG);\r\n",
     "    if (0)\r\n        rdcu_cq_event(cq, RDCU_CQ_EV_RXFLAG);\r\n"),
    ("EV_TXEMPTY not set",
     "    if (cq->txcount == 0)\r\n        rdcu_cq_event(cq, RDCU_CQ_EV_TXEMPTY);\r\n",
     "    if (0)\r\n        rdcu_cq_event(cq, RDCU_CQ_EV_TXEMPTY);\r\n"),
    ("a line's state taken for its edge",
     "    if (chg & RDCU_CQ_LINE_CTS)\r\n        rdcu_cq_event(cq, RDCU_CQ_EV_CTS);\r\n",
     "    if (cur & RDCU_CQ_LINE_CTS)\r\n        rdcu_cq_event(cq, RDCU_CQ_EV_CTS);\r\n"),
    ("the CTS hold not in COMSTAT",
     "            st |= RDCU_CQ_CSTF_CTSHOLD;\r\n",
     "            { }\r\n"),
    ("XON not sent when the receive queue falls to XonLim",
     "    } else if (cq->xoff_char) {\r\n        cq->flow = RDCU_CQ_FLOW_XON;\r\n",
     "    } else if (0) {\r\n        cq->flow = RDCU_CQ_FLOW_XON;\r\n"),
    ("the XON owed only while the DCB still has fInX",
     "    } else if (cq->xoff_char) {\r\n        cq->flow = RDCU_CQ_FLOW_XON;\r\n",
     "    } else if (cq->dcb.fInX) {\r\n        cq->flow = RDCU_CQ_FLOW_XON;\r\n"),
    ("XOFF not sent when the receive queue reaches the point",
     "    if (cq->dcb.fInX) {\r\n        send_xoff(cq);\r\n",
     "    if (0) {\r\n        send_xoff(cq);\r\n"),
    ("XON sent without an XOFF",
     "    } else if (cq->xoff_char) {\r\n        cq->flow = RDCU_CQ_FLOW_XON;\r\n",
     "    } else if (cq->xoff_sent) {\r\n        cq->flow = RDCU_CQ_FLOW_XON;\r\n"),
    ("the XON character read from the DCB at XonLim",
     "        cq->flowc = cq->xon_owed;\r\n",
     "        cq->flowc = (unsigned char)cq->dcb.XonChar;\r\n"),
    ("the XON owed not taken from the DCB that sent the XOFF",
     "    cq->xon_owed = (unsigned char)cq->dcb.XonChar;\r\n",
     "    cq->xon_owed = 0x11;\r\n"),
    ("the XOFF character read from the DCB when it is taken",
     "    cq->flow = 0;\r\n    return (int)cq->flowc;\r\n",
     "    if (cq->flow == RDCU_CQ_FLOW_XOFF)\r\n        cq->flowc = (unsigned char)cq->dcb.XoffChar;\r\n    cq->flow = 0;\r\n    return (int)cq->flowc;\r\n"),
    ("XON sent one byte below XonLim",
     "    if (!cq->external_flow && cq->rxcount <= cq->dcb.XonLim)\r\n",
     "    if (!cq->external_flow && cq->rxcount < cq->dcb.XonLim)\r\n"),
    ("the XOFF point one byte late",
     "    if (!cq->external_flow && cq->rxcount >= cq->xoff_point && !cq->xoff_sent)\r\n",
     "    if (!cq->external_flow && cq->rxcount > cq->xoff_point && !cq->xoff_sent)\r\n"),
    ("DTR not dropped at the XOFF point",
     "        cq->dtr = 0;\r\n        cq->drop |= RDCU_CQ_DROP_DTR;\r\n",
     "        cq->drop |= RDCU_CQ_DROP_DTR;\r\n"),
    ("DTR not raised at XonLim",
     "        cq->dtr = cq->dcb.fDtrDisable ? 0 : 1;\r\n",
     "        cq->dtr = 0;\r\n"),
    ("cflush of the receive queue not raising the flow",
     "        cq->rxcount = 0;\r\n        cq->idle = 0;\r\n",
     "        cq->idle = 0;\r\n"),
    ("cflush of the receive queue not arming the receive trigger again",
     "        rx_xon_check(cq);\r\n        rx_rearm(cq);\r\n    } else {\r\n",
     "        rx_xon_check(cq);\r\n    } else {\r\n"),
    ("a DCB clearing fOutX keeping the hold of an XOFF received",
     "    if (!cq->external_flow && !cq->dcb.fOutX)\r\n        cq->xoff_held &= (unsigned char)~RDCU_CQ_HELD_RX;\r\n",
     ""),
    ("a DCB clearing fOutX releasing the application's SETXOFF",
     "        cq->xoff_held &= (unsigned char)~RDCU_CQ_HELD_RX;\r\n",
     "        cq->xoff_held = 0;\r\n"),
    ("a DCB with fBinary keeping the end of the input seen in text mode",
     "    if (cq->dcb.fBinary)\r\n        cq->eof = 0;\r\n",
     ""),
    ("cflush of the receive queue keeping the end of the input",
     "        cq->eof = 0;            /* the input flushed, its end with it */\r\n",
     ""),
    ("new queues keeping the end of the input",
     "    cq->idle = 0;\r\n    cq->eof = 0;\r\n",
     "    cq->idle = 0;\r\n"),
    ("a receive cause due for bytes read or flushed kept when the trigger is armed again",
     "        cq->sent &= (unsigned char)~RDCU_CQ_CN_RECEIVE;\r\n        cq->due &= (unsigned char)~RDCU_CQ_CN_RECEIVE;\r\n        cq->posting &= (unsigned char)~RDCU_CQ_CN_RECEIVE;\r\n    }\r\n}\r\n",
     "        cq->sent &= (unsigned char)~RDCU_CQ_CN_RECEIVE;\r\n    }\r\n}\r\n"),
    ("an emptied queue not arming a receive trigger of 0",
     "        (cq->rxcount < cq->recv_trig || cq->rxcount == 0)) {\r\n",
     "        (cq->rxcount < cq->recv_trig)) {\r\n"),
    ("a transmit cause due kept when the trigger is armed again",
     "        cq->sent &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;\r\n        cq->due &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;\r\n        cq->posting &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;\r\n        return;\r\n",
     "        cq->sent &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;\r\n        return;\r\n"),
    ("a transmit trigger of 0 not armed by a byte queued",
     "    if (cq->notify_on && cq->send_trig == 0) {\r\n        cq->sent &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;\r\n",
     "    if (0) {\r\n        cq->sent &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;\r\n"),
    ("a transmit trigger of 0 not armed at the enable with bytes queued",
     "    if (cq->send_trig == 0 && cq->txcount != 0)\r\n        cq->sent = 0;\r\n",
     ""),
    ("a transmit trigger of 0 never due",
     "    if (count >= cq->send_trig && count != 0) {\r\n",
     "    if (count >= cq->send_trig) {\r\n"),
    ("new queues keeping the old XOFF point",
     "    set_xoff_point(cq);\r\n    if (cq->notify_on) {\r\n",
     "    if (cq->notify_on) {\r\n"),
    ("new queues keeping triggers past their size",
     "        cq->recv_trig = trig_clamp(cq->recv_trig, rxsize);\r\n",
     "        ;\r\n"),
    ("new queues keeping a receive cause due for the old queue",
     "    }\r\n    rx_rearm(cq);\r\n    cq->idle = 0;\r\n",
     "    }\r\n    cq->idle = 0;\r\n"),
    ("an XON not yet sent overwritten by a second XOFF",
     "    if (cq->flow == RDCU_CQ_FLOW_XON) {\r\n        cq->flow = 0;\r\n        cq->xon_owed = cq->flowc;\r\n        cq->xoff_char = 1;\r\n        return;\r\n    }\r\n",
     ""),
    ("an XOFF not yet sent answered by an XON",
     "    if (cq->flow == RDCU_CQ_FLOW_XOFF) {\r\n        /* the XOFF was never sent: it is withdrawn, and no XON is owed */\r\n        cq->flow = 0;\r\n    } else if (cq->xoff_char) {\r\n",
     "    if (cq->xoff_char) {\r\n"),
    ("new queues not releasing an XOFF still owed",
     "    cq->eof = 0;\r\n    /* an emptied receive queue owes the far end its XON and its lines */\r\n    rx_xon_check(cq);\r\n",
     "    cq->eof = 0;\r\n"),
    ("cflush of the transmit queue not emptying it",
     "        cq->txput = 0;\r\n        cq->txcount = 0;\r\n",
     "        cq->txput = 0;\r\n"),
    ("an XOFF received not holding the output",
     "                cq->xoff_held |= RDCU_CQ_HELD_RX;\r\n                return 0;\r\n",
     "                return 0;\r\n"),
    ("an XON received not releasing the output",
     "                cq->xoff_held = 0;\r\n                return 0;\r\n",
     "                return 0;\r\n"),
    ("an XON with a full receive queue not clearing the hold",
     "            if (b == (unsigned char)cq->dcb.XonChar) {\r\n                cq->xoff_held = 0;\r\n                return 0;\r\n            }\r\n",
     "            if (b == (unsigned char)cq->dcb.XonChar) {\r\n                if (cq->rxcount < cq->rxsize)\r\n                    cq->xoff_held = 0;\r\n                return 0;\r\n            }\r\n"),
    ("SETXOFF not holding the output",
     "    case RDCU_CQ_SETXOFF:\r\n        cq->xoff_held |= RDCU_CQ_HELD_APP;\r\n",
     "    case RDCU_CQ_SETXOFF:\r\n        ;\r\n"),
    ("SETXON not releasing the output",
     "    case RDCU_CQ_SETXON:\r\n        cq->xoff_held = 0;\r\n",
     "    case RDCU_CQ_SETXON:\r\n        ;\r\n"),
    ("CLRRTS raising the line",
     "    case RDCU_CQ_CLRRTS:\r\n        cq->rts = 0;\r\n",
     "    case RDCU_CQ_CLRRTS:\r\n        cq->rts = 1;\r\n"),
    ("RTS raised with fRtsDisable",
     "    cq->dtr = cq->dcb.fDtrDisable ? 0 : 1;\r\n    cq->rts = cq->dcb.fRtsDisable ? 0 : 1;\r\n",
     "    cq->dtr = cq->dcb.fDtrDisable ? 0 : 1;\r\n    cq->rts = 1;\r\n"),
    ("a second immediate byte taken",
     "    if (cq->txim)\r\n        return 0x4000;\r\n",
     "    if (0)\r\n        return 0x4000;\r\n"),
    ("the immediate byte not first",
     "    if (cq->txim) {\r\n        *b = cq->tximc;\r\n",
     "    if (0) {\r\n        *b = cq->tximc;\r\n"),
    ("a held output transmitted",
     "    if (rdcu_cq_held(cq))\r\n        return 0;\r\n",
     "    if (0)\r\n        return 0;\r\n"),
    ("the receive trigger re-armed at the trigger, not below it",
     "    if (cq->rxcount < cq->recv_trig) {\r\n",
     "    if (cq->rxcount <= cq->recv_trig) {\r\n"),
    ("the transmit trigger armed at it, not above it",
     "    if (count >= cq->send_trig && count != 0) {\r\n",
     "    if (count > cq->send_trig && count != 0) {\r\n"),
    ("the transmit trigger due while still armed",
     "    if (!(cq->sent & RDCU_CQ_CN_TRANSMIT))\r\n",
     "    if (1)\r\n"),
    ("the transmit trigger armed at the enable",
     "    cq->sent = RDCU_CQ_CN_TRANSMIT;\r\n",
     "    cq->sent = 0;\r\n"),
    ("a trigger past the queue not taken to the queue less ten",
     "        trig = size > 10 ? size - 10 : 0;\r\n",
     "        trig = size;\r\n"),
    ("the rested receive posted on the first tick",
     "    if (!cq->idle) {\r\n        cq->idle = 1;\r\n        return;\r\n    }\r\n",
     "    if (!cq->idle) {\r\n        cq->idle = 1;\r\n    }\r\n"),
    ("a received byte not marking the queue as not rested",
     "    cq->idle = 0;\r\n    if ((err & RDCU_CQ_CE_RXPARITY) && cq->dcb.fPeChar) {\r\n",
     "    if ((err & RDCU_CQ_CE_RXPARITY) && cq->dcb.fPeChar) {\r\n"),
    ("a posted receive not marked sent",
     "    cq->sent |= (unsigned char)(bits &\r\n                (RDCU_CQ_CN_RECEIVE | RDCU_CQ_CN_TRANSMIT));\r\n",
     "    cq->sent |= (unsigned char)0;\r\n"),
    ("a read below the trigger not arming the receive trigger again",
     "    cq->rxcount--;\r\n    rx_rearm(cq);\r\n",
     "    cq->rxcount--;\r\n"),
    ("a byte past the queue's size accepted",
     " || cq->rxcount >= cq->rxsize ||",
     " || cq->rxcount > cq->rxsize ||"),
    ("CE_RXOVER not set on a full queue",
     "        cq->err |= RDCU_CQ_CE_RXOVER;\r\n",
     "        ;\r\n"),
    ("the transmit queue's fullness not refused",
     "    if (cq->txsize == 0 || cq->txcount >= cq->txsize) {\r\n",
     "    if (cq->txsize == 0 || cq->txcount > cq->txsize) {\r\n"),
    ("the error word not cleared by stacom",
     "    cq->err = 0;\r\n",
     "    ;\r\n"),
    ("EofChar not remembered",
     "            cq->eof = 1;\r\n",
     "            ;\r\n"),
    ("EofChar queued as data with fBinary clear",
     "        if (!cq->discard_rx && !cq->dcb.fBinary &&\r\n            b == (unsigned char)cq->dcb.EofChar) {\r\n            cq->eof = 1;\r\n            return 0;\r\n        }\r\n",
     "        if (0) {\r\n            cq->eof = 1;\r\n            return 0;\r\n        }\r\n"),
    ("fNull not stripping a null",
     "        if (b == 0 && cq->dcb.fNull)\r\n",
     "        if (0 && cq->dcb.fNull)\r\n"),
    ("the byte not masked to ByteSize",
     "        b = (unsigned char)(b & cq->rxm);\r\n",
     "        b = (unsigned char)b;\r\n"),
    ("PeChar not replacing a parity error",
     "        b = (unsigned char)cq->dcb.PeChar;\r\n",
     "        b = (unsigned char)b;\r\n"),
    ("a parity error recorded with parity off",
     "    if (!cq->external_flow && !cq->dcb.fParity)\r\n        line &= ~RDCU_CQ_CE_RXPARITY;\r\n",
     "    if (0)\r\n        line &= ~RDCU_CQ_CE_RXPARITY;\r\n"),
    ("a DCB of 4 bits accepted",
     "    if (dcb->ByteSize > 8 || dcb->ByteSize < 5)\r\n",
     "    if (dcb->ByteSize > 8 || dcb->ByteSize < 4)\r\n"),
    ("a DCB of parity 5 accepted",
     "    if (dcb->Parity > 4)\r\n",
     "    if (dcb->Parity > 5)\r\n"),
    ("a DCB of 3 stop bits accepted",
     "    if (dcb->StopBits > 2)\r\n",
     "    if (dcb->StopBits > 3)\r\n"),
    ("1.5 stop bits accepted with 8-bit words",
     "    if (dcb->StopBits == 1 && dcb->ByteSize != 5)\r\n",
     "    if (0)\r\n"),
    ("a DCB of 2 baud accepted",
     "        if (br <= 2)\r\n",
     "        if (br < 2)\r\n"),
    ("a reserved baud-rate index accepted",
     "        default:\r\n            return RDCU_CQ_IE_BAUDRATE;\r\n",
     "        default:\r\n            break;\r\n"),
    ("fParity kept with parity none",
     "    if (cq->dcb.Parity == 0)\r\n        cq->dcb.fParity = 0;\r\n",
     "    if (0)\r\n        cq->dcb.fParity = 0;\r\n"),
    ("a DCB change enabling DTR flow not recording the drop",
     "        if (cq->dcb.fDtrflow && !cq->dcb.fDtrDisable) {\r\n            cq->dtr = 0;\r\n            cq->drop |= RDCU_CQ_DROP_DTR;\r\n        } else {\r\n",
     "        if (cq->dcb.fDtrflow && !cq->dcb.fDtrDisable) {\r\n            cq->dtr = 0;\r\n        } else {\r\n"),
    ("a DCB change enabling RTS flow not recording the drop",
     "        if (cq->dcb.fRtsflow && !cq->dcb.fRtsDisable) {\r\n            cq->rts = 0;\r\n            cq->drop |= RDCU_CQ_DROP_RTS;\r\n        } else {\r\n",
     "        if (cq->dcb.fRtsflow && !cq->dcb.fRtsDisable) {\r\n            cq->rts = 0;\r\n        } else {\r\n"),
    ("a DCB change clearing DTR flow leaving the drop owed",
     "        } else {\r\n            cq->drop &= (unsigned char)~RDCU_CQ_DROP_DTR;\r\n        }\r\n",
     "        }\r\n"),
    ("a DCB change clearing RTS flow leaving the drop owed",
     "        } else {\r\n            cq->drop &= (unsigned char)~RDCU_CQ_DROP_RTS;\r\n        }\r\n",
     "        }\r\n"),
    ("a DCB change enabling fInX after the point not sending XOFF",
     "        if (cq->dcb.fInX && !cq->xoff_char)\r\n            send_xoff(cq);\r\n",
     ""),
    ("a DCB change leaving nothing owed keeping the request",
     "        if (cq->drop == 0 && !cq->xoff_char)\r\n            cq->xoff_sent = 0;\r\n        else\r\n            rx_xon_check(cq);\r\n",
     "        rx_xon_check(cq);\r\n"),
    ("a DCB change raising XonLim to the count not releasing",
     "        else\r\n            rx_xon_check(cq);\r\n",
     "        else {\r\n        }\r\n"),
    ("a DCB change enabling flow on a full queue not asking",
     "    } else if (cq->rxcount != 0 && cq->rxcount >= cq->xoff_point) {\r\n",
     "    } else if (0) {\r\n"),
    ("a DCB change asking with an empty queue",
     "cq->rxcount != 0 && cq->rxcount >= cq->xoff_point",
     "cq->rxcount >= cq->xoff_point"),
    ("sndcom returns a past error on successful enqueue",
     "    return 0;\r\n}\r\n\r\nvoid rdcu_cq_tx_commit",
     "    return (int)cq->err;\r\n}\r\n\r\nvoid rdcu_cq_tx_commit"),
    ("sndcom returns the accumulated error on a full queue",
     "        return RDCU_CQ_CE_TXFULL;\r\n",
     "        return (int)cq->err;\r\n"),
    ("wrap the transmit index sum at word width before reducing it",
     "count < tail ? cq->txget + count : count - tail",
     "(unsigned short)(cq->txget + count) % cq->txsize"),
    ("cevt clears pending events when changing the mask",
     "    cq->evtmask = mask;\r\n",
     "    cq->evtmask = mask;\r\n    cq->evt &= mask;\r\n"),
    ("close queues ordinary receive data",
     "    if (cq->discard_rx) {\r\n",
     "    if (0) {\r\n"),
    ("close keeps an incoming EOF",
     "if (!cq->discard_rx && !cq->dcb.fBinary &&",
     "if (!cq->dcb.fBinary &&"),
    ("close drops incoming XON and XOFF",
     "        if (!cq->external_flow && cq->dcb.fOutX) {\r\n",
     "        if (!cq->external_flow && !cq->discard_rx && cq->dcb.fOutX) {\r\n"),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--src", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("comqalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("comqalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, "rdcucomq.c"), "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "comqmodel.exe" if os.name == "nt" else "comqmodel")
        c = [x.replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("comqalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("comqmodel: FAIL ")]
        if r.returncode != 1 or not fails:
            print("comqalter: %d (%s): expected an assertion failure, got exit %d\n%s" %
                  (n, what, r.returncode, out))
            return 1
        if what == "wrap the transmit index sum at word width before reducing it":
            expected = "comqmodel: FAIL TX index crosses the 16-bit word boundary"
            if expected not in fails:
                print("comqalter: %d (%s): expected %s\n%s" % (n, what, expected, out))
                return 1
            fails = [expected]
        print("comqalter: %d (%s): failed as it must, %s" % (n, what, fails[0]))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("comqalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
