#!/usr/bin/env python3
"""comualter.py - altered copies of src/comm/rdcucomu.c that comumodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0016, step 7a).
Each alteration breaks one rule and its text must occur exactly once.
The compile command puts {inc}, the altered copy's folder, first on the
include path and writes the test program to {exe}.
"""
import argparse
import os
import subprocess
import sys

sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    ("reject five data bits with StopBits=2 on all Windows versions",
     "    if (!ur->win30 && dcb->ByteSize == 5 && dcb->StopBits == 2)",
     "    if (dcb->ByteSize == 5 && dcb->StopBits == 2)"),
    ("lose the Windows 3.0 rate when applying the queue's DCB",
     "rdcu_cq_setdcb(ur->cq, dcb, now, ur->win30);",
     "rdcu_cq_setdcb(ur->cq, dcb, now, 0);"),
    ("restore a Windows 3.0 UART using Windows 3.1 DCB rules",
     "    unsigned divisor = rdcu_ur_dcbcheck(ur, dcb) ? 0 : ur_divisor(dcb);",
     "    unsigned divisor;\r\n"
     "    ur->win30 = 0;\r\n"
     "    divisor = rdcu_ur_dcbcheck(ur, dcb) ? 0 : ur_divisor(dcb);"),
    ("reject an idle UART with OUT2 set",
     "    return (ier & UR_IER_MASK) == 0;\r\n",
     "    return (ier & UR_IER_MASK) == 0 && !(ur_in(ur, UR_MCR) & UR_MCR_OUT2);\r\n"),
    ("accept a busy UART with OUT2 set",
     "    return (ier & UR_IER_MASK) == 0;\r\n",
     "    return (ier & UR_IER_MASK) == 0 || (ur_in(ur, UR_MCR) & UR_MCR_OUT2);\r\n"),
    ("use IER bits outside the enable mask to decide whether the UART is idle",
     "    return (ier & UR_IER_MASK) == 0;\r\n",
     "    return ier == 0;\r\n"),
    ("ignore the THRE enable bit when checking whether the UART is idle",
     "    return (ier & UR_IER_MASK) == 0;\r\n",
     "    return (ier & UR_IER_BASE) == 0;\r\n"),
    ("ignore the receive data enable bit when checking whether the UART is idle",
     "    return (ier & UR_IER_MASK) == 0;\r\n",
     "    return (ier & (UR_IER_MASK & ~0x01)) == 0;\r\n"),
    ("read IER without clearing DLAB in the idle check",
     "    lcr = ur_in(ur, UR_LCR);\r\n"
     "    ur_out(ur, UR_LCR, (unsigned char)(lcr & ~UR_LCR_DLAB));\r\n"
     "    ier = ur_in(ur, UR_IER);\r\n"
     "    ur_out(ur, UR_LCR, lcr);\r\n"
     "    return (ier & UR_IER_MASK) == 0;\r\n",
     "    lcr = ur_in(ur, UR_LCR);\r\n"
     "    ier = ur_in(ur, UR_IER);\r\n"
     "    ur_out(ur, UR_LCR, lcr);\r\n"
     "    return (ier & UR_IER_MASK) == 0;\r\n"),
    ("leave DLAB clear after the idle check",
     "    ur_out(ur, UR_LCR, lcr);\r\n"
     "    return (ier & UR_IER_MASK) == 0;\r\n",
     "    return (ier & UR_IER_MASK) == 0;\r\n"),
    ("probe a zero base",
     "    if (ur->base == 0 || ur->base > 0xFFF8u)\r\n",
     "    if (ur->base > 0xFFF8u)\r\n"),
    ("allow an I/O window to cross the 16-bit port limit",
     "    if (ur->base == 0 || ur->base > 0xFFF8u)\r\n",
     "    if (ur->base == 0)\r\n"),
    ("write a floating port before rejecting it",
     "    if (lcr == 0xFF && mcr == 0xFF)\r\n",
     "    if (0 && lcr == 0xFF && mcr == 0xFF)\r\n"),
    ("accept a stuck LCR",
     "    if (echo != trial || ur_in(ur, UR_LCR) != lcr)\r\n",
     "    if (0 && (echo != trial || ur_in(ur, UR_LCR) != lcr))\r\n"),
    ("accept an IER that cannot be enabled",
     "    ier_ok = (ur_in(ur, UR_IER) & UR_IER_MASK) == UR_IER_MASK;\r\n",
     ""),
    ("leave the IRQ output live while exercising IER",
     "    if (mcr & UR_MCR_OUT2)\r\n"
     "        ur_out(ur, UR_MCR, (unsigned char)(mcr & ~UR_MCR_OUT2));\r\n",
     ""),
    ("drop OUT2 with IER still enabled",
     "    ier = ur_in(ur, UR_IER);\r\n"
     "    ur_out(ur, UR_IER, 0);\r\n",
     "    ier = ur_in(ur, UR_IER);\r\n"
     "    if (mcr & UR_MCR_OUT2)\r\n"
     "        ur_out(ur, UR_MCR, (unsigned char)(mcr & ~UR_MCR_OUT2));\r\n"
     "    ur_out(ur, UR_IER, 0);\r\n"),
    ("read and acknowledge line status during detection",
     "    if (lcr == 0xFF && mcr == 0xFF)\r\n",
     "    if (lcr == 0xFF && ur_in(ur, UR_LSR) == 0xFF && mcr == 0xFF)\r\n"),
    ("leave the scratch test pattern in the register",
     "    ur_out(ur, UR_SCR, scratch);\r\n",
     "    ur_out(ur, UR_SCR, (unsigned char)(scratch ^ 1));\r\n"),
    ("probe FCR even when the FIFO is enabled",
     "        if (fifo == 0) {\r\n",
     "        if (1) {\r\n"),
    ("treat the original 16550's FIFO as usable",
     "        else if (fifo == UR_IIR_FIFO_ON)\r\n            ur->type = RDCU_UR_16550;\r\n",
     "        else if (fifo == UR_IIR_FIFO_ON)\r\n            ur->type = RDCU_UR_16550A;\r\n"),
    ("do not restore IER after probe",
     "    ur_out(ur, UR_IER, ier);\r\n    ur_out(ur, UR_LCR, lcr);\r\n",
     "    ur_out(ur, UR_IER, (unsigned char)(ier & 0));\r\n    ur_out(ur, UR_LCR, lcr);\r\n"),
    ("restore MCR before IER and LCR",
     "    ur_out(ur, UR_IER, ier);\r\n"
     "    ur_out(ur, UR_LCR, lcr);\r\n"
     "    if (mcr & UR_MCR_OUT2)\r\n"
     "        ur_out(ur, UR_MCR, mcr);\r\n",
     "    if (mcr & UR_MCR_OUT2)\r\n"
     "        ur_out(ur, UR_MCR, mcr);\r\n"
     "    ur_out(ur, UR_IER, ier);\r\n"
     "    ur_out(ur, UR_LCR, lcr);\r\n"),
    ("use a recomputed divisor for CBR_14400",
     "1047, 384, 192, 96, 48, 24, 12, 9,",
     "1047, 384, 192, 96, 48, 24, 12, 8,"),
    ("lose the low quotient bit for numeric baud",
     "(57600u % rate >= rate - rate / 2u)",
     "(57600u % rate >= rate)"),
    ("leave OUT2 unchanged",
     "(ur->cq->rts ? UR_MCR_RTS : 0) | UR_MCR_OUT2);",
     "(ur->cq->rts ? UR_MCR_RTS : 0));"),
    ("do not apply the DCB parity",
     "(dcb->ByteSize - 5) | parity[dcb->Parity]);",
     "(dcb->ByteSize - 5) | parity[0]);"),
    ("silently program 1.5 stop bits for a five-bit two-stop-bit request",
     "    if (!ur->win30 && dcb->ByteSize == 5 && dcb->StopBits == 2)\r\n"
     "        return RDCU_CQ_IE_DEFAULT;\r\n",
     ""),
    ("do not program the stop bit",
     "        ur->lcr |= UR_LCR_STOP;\r\n",
     "        ur->lcr &= (unsigned char)~UR_LCR_STOP;\r\n"),
    ("discard an active break on DCB change",
     "(ur->lcr & UR_LCR_BREAK) |",
     "(ur->lcr & 0) |"),
    ("open without both queues installed",
     "    if (!ur->cq->rx || !ur->cq->tx || !ur->cq->rxsize || !ur->cq->txsize)\r\n"
     "        return RDCU_CQ_IE_MEMORY;\r\n",
     ""),
    ("ignore the FIFO override",
     "    if (ur->type == RDCU_UR_16550A && fifo) {\r\n",
     "    if (ur->type == RDCU_UR_16550A && (fifo || 1)) {\r\n"),
    ("enable FIFO without clearing it",
     "        ur_out(ur, UR_FCR, UR_FCR_ENABLE | UR_FCR_TRIG14 | UR_FCR_CLEAR);\r\n",
     "        ur_out(ur, UR_FCR, UR_FCR_ENABLE | UR_FCR_TRIG14);\r\n"),
    ("select the four-byte FIFO trigger",
     "#define UR_FCR_TRIG14   0xC0",
     "#define UR_FCR_TRIG14   0x40"),
    ("change the divisor with interrupts enabled",
     "    ur_out(ur, UR_IER, 0);\r\n    ur_apply(ur, dcb, divisor, now);\r\n",
     "    ur_apply(ur, dcb, divisor, now);\r\n"),
    ("discard the original 16550's prior FIFO mode at close",
     "    if (ur->type >= RDCU_UR_16550)\r\n        ur_out(ur, UR_FCR, ur->saved_fifo ?",
     "    if (ur->type == RDCU_UR_16550A)\r\n        ur_out(ur, UR_FCR, ur->saved_fifo ?"),
    ("close with the current divisor instead of the saved divisor",
     "    ur_write_divisor(ur, ur->saved_lcr, ur->saved_divisor);\r\n",
     "    ur_write_divisor(ur, ur->saved_lcr, ur->saved_divisor ^ 1);\r\n"),
    ("close with the current MCR",
     "    ur_out(ur, UR_MCR, ur->saved_mcr);\r\n",
     "    ur_out(ur, UR_MCR, ur->mcr);\r\n"),
    ("close without restoring the saved DLAB",
     "    ur_out(ur, UR_LCR, ur->saved_lcr);\r\n",
     "    ur_out(ur, UR_LCR, (unsigned char)(ur->saved_lcr & ~UR_LCR_DLAB));\r\n"),
    ("leave an active break in the queue at close",
     "    rdcu_cq_break(ur->cq, 0);\r\n",
     ""),
    ("leave TX interrupts enabled when idle",
     "(on ? UR_IER_TX : 0));",
     "(on ? UR_IER_TX : (ur->ier & UR_IER_TX)));"),
    ("treat THR as empty regardless of LSR",
     "        if (lsr & UR_LSR_THRE) {\r\n",
     "        if (1) {\r\n"),
    ("drop error information on a transmit poll",
     "        if (lsr & UR_LSR_ERRORS)\r\n            ur_rx_byte(ur, lsr);\r\n",
     ""),
    ("map overrun to the software queue error",
     "        err |= RDCU_CQ_CE_OVERRUN;\r\n",
     "        err |= RDCU_CQ_CE_RXOVER;\r\n"),
    ("drop the parity error",
     "        err |= RDCU_CQ_CE_RXPARITY;\r\n",
     "        err |= 0;\r\n"),
    ("drop the framing error",
     "        err |= RDCU_CQ_CE_FRAME;\r\n",
     "        err |= 0;\r\n"),
    ("drop the break error",
     "        err |= RDCU_CQ_CE_BREAK;\r\n",
     "        err |= 0;\r\n"),
    ("read RBR with a break but no data ready",
     "    if (lsr & UR_LSR_DR)\r\n        rdcu_cq_rx",
     "    if (1)\r\n        rdcu_cq_rx"),
    ("queue a fabricated byte for line status without DR",
     "        rdcu_cq_rx_status(ur->cq, err);\r\n",
     "        rdcu_cq_rx(ur->cq, 0, err);\r\n"),
    ("ignore character timeouts",
     "        case UR_IIR_TIMEOUT:\r\n",
     ""),
    ("transmit before refreshing an enabled modem hold",
     "                ur_modem(ur, now);\r\n",
     "                (void)now;\r\n"),
    ("discard latched modem transitions",
     "    rdcu_cq_modem_status(ur->cq, lines, changed, now);\r\n",
     "    rdcu_cq_modem_status(ur->cq, lines, changed & 0, now);\r\n"),
    ("time out a cached hold without reading live modem status",
     "    if (ur->cq->hold)\r\n        ur_modem(ur, now);\r\n",
     ""),
    ("do not service modem status",
     "        case UR_IIR_MODEM:\r\n            ur_modem(ur, now);\r\n",
     "        case UR_IIR_MODEM:\r\n            (void)now;\r\n"),
    ("discard DSR",
     "        lines |= RDCU_CQ_LINE_DSR;\r\n",
     "        lines |= 0;\r\n"),
    ("discard DCD",
     "        lines |= RDCU_CQ_LINE_RLSD;\r\n",
     "        lines |= 0;\r\n"),
    ("always claim a shared IRQ",
     "    return i != 0;\r\n}\r\n\r\nvoid rdcu_ur_kick",
     "    return 1;\r\n}\r\n\r\nvoid rdcu_ur_kick"),
    ("ISR permits a 65th pass",
     "#define UR_ISR_LIMIT    64",
     "#define UR_ISR_LIMIT    65"),
    ("receive loop runs beyond a FIFO's depth",
     "    for (i = 0; i < ur->depth; i++) {\r\n",
     "    for (i = 0; i <= ur->depth; i++) {\r\n"),
    ("fill only one byte even with a working FIFO",
     "i < ur->depth && ur_tx_ready(ur)",
     "i < 1 && ur_tx_ready(ur)"),
    ("kick relies on IIR instead of polling THRE",
     "       Look at THRE even if the transmit interrupt was already armed. */\r\n    ur_transmit(ur, now);\r\n",
     "       Look at THRE even if the transmit interrupt was already armed. */\r\n    (void)now;\r\n"),
    ("leave an asserted IRQ pending after the ISR budget",
     "    if (ur->retry_irq)\r\n        rdcu_ur_isr(ur, now);\r\n",
     ""),
    ("tick does not restart a lost THRE",
     "    rdcu_cq_tick(ur->cq, now);\r\n    rdcu_ur_kick(ur, now);\r\n",
     "    rdcu_cq_tick(ur->cq, now);\r\n"),
    ("tick skips queue timeouts",
     "    rdcu_cq_tick(ur->cq, now);\r\n",
     "    (void)now;\r\n"),
    ("set break in the queue but not on the line",
     "        ur->lcr |= UR_LCR_BREAK;\r\n",
     "        ur->lcr |= 0;\r\n"),
    ("hold flow-control characters behind a received XOFF",
     "    return cq->flow || (!cq->xoff_held && (cq->txim || cq->txcount));\r\n",
     "    return !cq->xoff_held && (cq->flow || cq->txim || cq->txcount);\r\n"),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--src", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("comualter: no compile command")
    with open(a.src, "rb") as f:
        source = f.read().decode("ascii")

    def one(item):
        number, (what, old, new) = item
        label = "comualter: %d (%s)" % (number, what)
        count = source.count(old)
        if count != 1:
            print("%s: alteration text occurs %d times" % (label, count))
            return 1
        folder = os.path.join(work, "a%02d" % number)
        os.makedirs(folder, exist_ok=True)
        with open(os.path.join(folder, "rdcucomu.c"), "wb") as f:
            f.write(source.replace(old, new).encode("ascii"))
        exe = os.path.join(folder, "comumodel.exe" if os.name == "nt" else "comumodel")
        try:
            os.unlink(exe)
        except FileNotFoundError:
            pass
        compile_cmd = [arg.replace("{inc}", folder).replace("{exe}", exe) for arg in cmd]
        result = altpar.run(compile_cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            cwd=folder, env=altpar.copy_env(folder))
        if result.returncode != 0:
            print("%s: the build failed:\n%s" % (label, result.stdout.decode("ascii", "replace")))
            return 1
        if not os.path.isfile(exe):
            print("%s: the build did not produce its test executable" % label)
            return 1
        result = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        output = result.stdout.decode("ascii", "replace")
        fails = [line for line in output.splitlines() if line.startswith("comumodel: FAIL ")]
        if result.returncode != 1 or not fails:
            print("%s: expected a test assertion failure, got exit %d\n%s" %
                  (label, result.returncode, output))
            return 1
        if (what == "ignore the THRE enable bit when checking whether the UART is idle" and
                "comumodel: FAIL THRE interrupt enable alone makes the UART busy" not in fails):
            print("%s: expected the THRE-only idle check to fail" % label)
            return 1
        if (what == "ignore the receive data enable bit when checking whether the UART is idle" and
                "comumodel: FAIL receive data interrupt enable alone makes the UART busy" not in fails):
            print("%s: expected the receive-data-only idle check to fail" % label)
            return 1
        print("%s: failed as it must, %s" % (label, fails[0]))
        return 0

    results = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if results is None:
        sys.exit(130)
    bad = sum(1 for result in results if result)
    print("comualter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
