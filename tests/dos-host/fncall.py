"""Decode and validate FNCALL.COM captures."""

import re
import struct


USBTREE_NODE_BYTES = 156


def fncall_blocks(lines):
    """FNCALL's answers: [(fn, arg0, arg1, arg2, buflen, ax, status, retlen, bytes)]"""
    out, cur = [], None
    for ln in lines:
        m = re.match(r"^FN ([0-9A-F]{4}) ([0-9A-F]{8}) ([0-9A-F]{8}) ([0-9A-F]{8}) ([0-9A-F]{8}): "
                     r"AX=([0-9A-F]{4}) status=([0-9A-F]{4}) retlen=([0-9A-F]{8})$", ln)
        if m:
            cur = [int(x, 16) for x in m.groups()] + [bytearray()]
            out.append(cur)
            continue
        m = re.match(r"^  ([0-9A-F]{4}):((?: [0-9A-F]{2})+)$", ln)
        if m and cur is not None:
            cur[8].extend(int(x, 16) for x in m.group(2).split())
    return out


def nodes_of(b, n):
    """Decode the 156-byte RDCU_FN_USBTREE nodes from rdcuapi.h."""
    r = []
    for i in range(n // USBTREE_NODE_BYTES):
        o = b[i * USBTREE_NODE_BYTES:(i + 1) * USBTREE_NODE_BYTES]
        r.append(dict(type=o[0], depth=o[1], speed=o[2], port=o[3], id=struct.unpack_from("<H", o, 4)[0],
                      parent=struct.unpack_from("<H", o, 6)[0], vid=struct.unpack_from("<H", o, 8)[0],
                      pid=struct.unpack_from("<H", o, 10)[0], cls=o[16], nports=o[20], driver=o[21], hctype=o[22],
                      config=o[23], maxpower=struct.unpack_from("<H", o, 24)[0],
                      ifaces=struct.unpack_from("<H", o, 26)[0], portstatus=struct.unpack_from("<I", o, 28)[0],
                      pciloc=struct.unpack_from("<I", o, 40)[0], mmio=struct.unpack_from("<I", o, 44)[0],
                      irq=o[48], luns=o[49], letters=bytes(o[52:60]).split(b"\0")[0].decode("ascii", "replace"),
                      manuf=bytes(o[60:92]).split(b"\0")[0].decode("ascii", "replace"),
                      product=bytes(o[92:132]).split(b"\0")[0].decode("ascii", "replace")))
    return r


def complete_invocations(transcript, count):
    errors = []
    check_completion("capture", transcript, count, errors.append)
    return not errors


def exact_dump(rows, size):
    """Require every byte exactly once, in the rows emitted by FNCALL."""
    if len(rows) != (size + 31) // 32:
        return False
    for offset, row in enumerate(rows):
        start = offset * 32
        if not re.fullmatch(r"  %04X:(?: [0-9A-F]{2}){%d}" %
                            (start, min(32, size - start)), row):
            return False
    return True


def check_completion(name, transcript, count, fail):
    """One FNCALL: done per invocation, with a CR LF terminator in the transcript."""
    invocations = []
    lines = transcript.splitlines(keepends=True)
    for line in lines:
        if line.startswith(("FN ", "TREE: ")):
            invocations.append([])
        if line.rstrip("\r\n") and invocations:
            invocations[-1].append(line)
    marker = "FNCALL: done\r\n"
    if (len(invocations) != count or lines.count(marker) != count or
            any(rows[-1] != marker or rows.count(marker) != 1 for rows in invocations)):
        fail("%s: expected one FNCALL: done per invocation" % name)
