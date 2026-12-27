"""Compare the Win16 COMM probe's answer files (design record 0016, step 7f)."""

import argparse
from difflib import SequenceMatcher
from io import StringIO
import json
from pathlib import Path
import re
import sys


ALLOW = Path(__file__).with_name("commcmp.allow.json")
END = ("GetCommError", "final,id=256,status=null")
SKIPPED_NO_QUEUES = ("Skipped", "no-queues", "safe", "-", "-")
SKIPPED_MODEM = {phase: ("Skipped", phase, "nomodem", "-", "-") for phase in
                 ("modem-low", "modem-high", "event-low", "event-high")}
SKIPPED_EVENTS = frozenset(SKIPPED_MODEM[phase] for phase in ("event-low", "event-high"))
# The stock Windows 3.1 standard-mode driver faults on INICOM with a bad id, so
# only its capture may skip that case (NOBADID). RDC's capture measures it.
SKIPPED_BAD_ID = ("Skipped", "bad-id", "nobadid", "-", "-")
BAD_ID_SETUP = ("3.10", "standard")
BAD_ID_ROWS = frozenset((call, args) for call in ("inicom", "cextfcn", "cflush", "trmcom")
                        for args in ("bad-id", "bad-id,retry"))
SKIPPED_CASES = (SKIPPED_NO_QUEUES, *SKIPPED_MODEM.values(), SKIPPED_BAD_ID)
# Stock leaves an LPT DCB uninitialized until the first SetCommState: its fields
# move between two stock runs, so the DCB this row of an LPT target shows is not
# compared. Its return and error word are.
LPT_INITIAL = ("GetCommState", "target,initial")
# An allowance may name where it applies: the Windows versions, the modes and the
# kinds of target port. A key left out applies everywhere.
SCOPES = {"versions": re.compile(r"3[.][0-9]{2}"),
          "modes": re.compile(r"real|standard|enhanced"),
          "ports": re.compile(r"COM|LPT"), "devices": re.compile(r"uart|ftdi")}


def row(text):
    fields = tuple(text.split("\t"))
    if fields[0] == "Skipped":
        if fields not in SKIPPED_CASES:
            raise ValueError("invalid skipped case")
        return fields
    if (len(fields) != 5 or not all(fields)
            or not all(32 <= ord(ch) <= 126 for field in fields for ch in field)
            or not re.fullmatch(r"-?[0-9]+|pointer|null|void|unavailable|ready|cancel|sample",
                                fields[2])
            or not re.fullmatch(r"-|[0-9A-F]{4}", fields[3])):
        raise ValueError("expected call, arguments, return, error word and output")
    return fields


HEADER = re.compile(r"version=(3[.][0-9]{2}),mode=(real|standard|enhanced),port=(COM[1-9]|LPT[1-3])")
IDENTITY = re.compile(r"file=(COMM[.]DRV|RDCUCOMM[.]DRV),fnv1a=([0-9A-F]{8})", re.I)
STATUS = re.compile(r"status=([0-9A-F]{2}),in=([0-9]+),out=([0-9]+)")
EVENT = re.compile(r"event=([0-9A-F]{4}),modem=([0-9A-F]{2})")
POSTS = re.compile(r"rx=([0-9]{1,5}),tx=([0-9]{1,5}),event=([0-9]{1,5}),other=([0-9]{1,5})")
OPTIONAL = {
    "suspend": "COMM,name=SUSPENDOPENCOMMPORTS,ordinal=17",
    "reactivate": "COMM,name=REACTIVATEOPENCOMMPORTS,ordinal=18",
    "write": "COMM,name=COMMWRITESTRING,ordinal=19",
    "read": "COMM,name=READCOMMSTRING,ordinal=20",
    "enable": "COMM,name=ENABLENOTIFICATION,ordinal=100",
    "notify": "USER,name=ENABLECOMMNOTIFICATION,ordinal=245",
}
OPEN = "port=target,rx=16,tx=16"
BAD_NAMES = ("<empty>", "BAD", "COM0", "COM10", "LPT0", "LPT4")
QUEUES = ((0, 0), (0, 16), (16, 0), (1, 1), (256, 256), (65535, 1), (1, 65535))
BAD_IDS = (-1, 127, 131, 255, 256)
IO_COUNTS = (0, 1, 8, 64)
ESCAPES = (*range(12), 32767, -1)
MASKS = ("0000", "0001", "0084", "3FFF", "FFFF")
BUILD_SPECS = (
    "", " 9600,n,8,1", ":9600,n,8,1", ":110,e,5,1.5", ":19200,o,7,2",
    ":9600,m,8,1", ":9600,s,8,1", ":0,n,8,1", ":9600,z,8,1", ":9600,n,4,1",
    ":9600,n,9,1", ":9600,n,8,3", ":9600,n,8,1,x",
)
THRESHOLDS = ((-1, -1), (0, 0), (1, 1), (16, 16), (17, 17),
              (32767, 32767), (-1, 1), (1, -1))

# Expected inputs of the DCB sweep in rdcucmt.c.
WORDS = (0, 1, 65534, 65535)
OCTETS = (0, 1, 127, 128, 255)
BITS = (0, 1)
FRAMING = (0, 1, 2, 3, 4, 5, 255)
DCB_FIELDS = (
    ("Id", (0, 3, 4, 127, 128, 130, 131, 255), "(void)0"),
    ("BaudRate", (0, 2, 3, 110, 9600, 19200, 57600, 0xFF0F,
                  *range(0xFF10, 0xFF1A), 0xFF1B, 0xFF1F, 0xFF20, 0xFFFF), "(void)0"),
    ("ByteSize", (0, 4, 5, 6, 7, 8, 9, 255), "d.StopBits = 0"),
    ("Parity", FRAMING, "d.fParity = 1"),
    ("StopBits", FRAMING, "d.ByteSize = 5"),
    ("StopBits", FRAMING, "d.ByteSize = 8"),
    *((field, WORDS, "(void)0") for field in ("RlsTimeout", "CtsTimeout", "DsrTimeout")),
    ("fBinary", BITS, "(void)0"),
    ("fRtsDisable", BITS, "(void)0"),
    ("fParity", BITS, "d.Parity = 2"),
    ("fOutxCtsFlow", BITS, "(void)0"),
    ("fOutxDsrFlow", BITS, "(void)0"),
    ("fDummy", (0, 3), "(void)0"),
    *((field, BITS, "(void)0") for field in
      ("fDtrDisable", "fOutX", "fInX", "fPeChar", "fNull", "fChEvt",
       "fDtrflow", "fRtsflow", "fDummy2")),
    ("XonChar", OCTETS, "(void)0"),
    ("XoffChar", OCTETS, "(void)0"),
    ("XonLim", WORDS, "(void)0"),
    ("XoffLim", WORDS, "(void)0"),
    *((field, OCTETS, "(void)0") for field in ("PeChar", "EofChar", "EvtChar")),
    ("TxDelay", WORDS, "(void)0"),
)
DCB_OUTPUT = (
    ("id", 255), ("baud", 65535), ("bits", 255), ("parity", 255), ("stop", 255),
    ("rls", 65535), ("cts", 65535), ("dsr", 65535), ("flags", None),
    ("xon", 255), ("xoff", 255), ("xonlim", 65535), ("xofflim", 65535),
    ("pe", 255), ("eof", 255), ("evt", 255), ("delay", 65535),
)
DCB = re.compile(",".join(name + "=" + (r"([01]{5}[0-3][01]{9})" if limit is None
                                        else r"([0-9]{1,5})")
                          for name, limit in DCB_OUTPUT))
BUFFERS = re.compile(r"oldrx=[0-9A-F]{2},newrx=[0-9A-F]{2},oldtx=[0-9A-F]{2},newtx=[0-9A-F]{2}")
CLOSE_DONE = (0, -2)
RESULT_TOKENS = {
    "GetProcAddress": ("pointer", "null"),
    "SetCommEventMask": ("pointer", "null"),
    "EventBlock": ("pointer",),
    "QueueBuffers": ("sample",),
    "WM_COMMNOTIFY": ("sample",),
    "Peer": ("ready", "cancel"),
    "Prerequisite": ("0", "1"),
    "SuspendOpenCommPorts": ("void",),
    "ReactivateOpenCommPorts": ("void",),
}


def read_answers(stream):
    answers = []
    seen = set()
    for number, line in enumerate(stream, 1):
        try:
            if not line.endswith("\n"):
                raise ValueError("unterminated line")
            fields = row(line.rstrip("\r\n"))
            key = fields[:2]
            if key in seen:
                raise ValueError("duplicate call and arguments")
        except ValueError as error:
            raise ValueError("line {}: {}".format(number, error)) from error
        seen.add(key)
        answers.append(fields)
    return answers


def capture_header(fields):
    call, args, version, error, identity = fields
    setup = HEADER.fullmatch(args)
    driver = IDENTITY.fullmatch(identity)
    if call != "Capture" or version != "2" or error != "-" or not setup or not driver:
        raise ValueError("missing or malformed capture header")
    return setup.groups(), tuple(part.upper() for part in driver.groups())


def validate_row(fields):
    if fields in SKIPPED_CASES:
        return
    call, args, result, error, output = fields
    if call in RESULT_TOKENS:
        valid = result in RESULT_TOKENS[call]
    elif re.fullmatch(r"-?[0-9]{1,10}", result):
        value = int(result)
        if call in ("EscapeCommFunction", "cextfcn"):
            valid = -(2**31) <= value < 2**31
        elif call in ("GetCommEventMask", "CommWriteString"):
            valid = 0 <= value <= 65535
        else:
            valid = -32768 <= value <= 32767
    else:
        valid = False
    if not valid:
        raise ValueError("malformed result at {}/{}".format(call, args))

    valid = error == "-"
    if call == "GetCommError":
        counts = STATUS.fullmatch(output)
        valid = error == "{:04X}".format(int(result) & 0xFFFF)
        if args.endswith(",status=null"):
            valid = valid and output == "-"
        else:
            valid = valid and counts and all(int(n) <= 65535 for n in counts.groups()[1:])
    elif call in ("GetCommState", "BuildCommDCB", "inicom"):
        dcb = DCB.fullmatch(output)
        valid = valid and dcb and all(limit is None or int(value) <= limit
                                      for value, (_, limit) in zip(dcb.groups(), DCB_OUTPUT))
    elif call in ("ReadComm", "ReadCommString"):
        count = 1 if args == "unget-user-byte" else int(args.rsplit("=", 1)[1])
        valid = valid and (len(output) == 2 * count and re.fullmatch(r"[0-9A-F]+", output)
                           if count else output == "-")
    elif (call == "SetCommEventMask" and args != "peer-modem" and result == "pointer"
          or call == "EventBlock"):
        valid = valid and EVENT.fullmatch(output)
    elif call == "QueueBuffers":
        valid = valid and BUFFERS.fullmatch(output)
    elif call == "WM_COMMNOTIFY":
        posts = POSTS.fullmatch(output)
        valid = valid and posts and all(int(count) <= 65535 for count in posts.groups())
    else:
        valid = valid and output == "-"
    if not valid:
        raise ValueError("malformed error or output at {}/{}".format(call, args))


def close_cases(need, call, phase):
    first = int(need(call, phase)[2])
    if first not in CLOSE_DONE:
        direct = call == "trmcom"
        need("cextfcn" if direct else "EscapeCommFunction", phase)
        need("cflush" if direct else "FlushComm", phase)
        retry = need(call, phase + ",retry")
        if int(retry[2]) not in CLOSE_DONE:
            raise ValueError("unconfirmed close at " + phase)


def direct_cases(need, skip_no_queues, skip_bad_id=False):
    need("Prerequisite", "ddk-entries", "1")
    need("Peer", "serial-ready", "ready")
    for phase in ("bad-id", "no-queues", "baud", "byte-size", "framing", "valid"):
        if phase == "no-queues" and skip_no_queues:
            need(*SKIPPED_NO_QUEUES[:3])
            continue
        if phase == "bad-id" and skip_bad_id:
            need(*SKIPPED_BAD_ID[:3])
            continue
        if phase not in ("bad-id", "no-queues"):
            need("setque", phase, "0")
        result = need("inicom", phase, "0" if phase == "valid" else None)[2]
        if phase != "valid" and int(result) == 0:
            close_cases(need, "trmcom", phase)
    need("inicom", "already-open")
    need("cextfcn", "replace-hold")
    need("sndcom", "replace-old-tx")
    need("Peer", "replace-old", "ready")
    state(need, "replace-before", rx=1, tx=1)
    need("Prerequisite", "replace-old-queued", "1")
    need("setque", "open,rx=8,tx=8")
    state(need, "replace-after")
    need("reccom", "replace-old-data")
    need("Peer", "replace-new", "ready")
    need("reccom", "replace-new-data")
    need("reccom", "replace-empty")
    need("sndcom", "replace-new-tx")
    need("QueueBuffers", "replacement")
    need("cflush", "replace-release,queue=0")
    need("cextfcn", "replace-release")
    close_cases(need, "trmcom", "direct")


def state(need, phase, rx=None, tx=None, hold=None):
    status = STATUS.fullmatch(need("GetCommError", phase)[4])
    if ((rx is not None and int(status[2]) != rx)
            or (tx is not None and int(status[3]) != tx)
            or (hold is not None and bool(int(status[1], 16) & 8) != hold)):
        raise ValueError("missing queue or hold precondition at " + phase)


def modem(need, phase, high, skip_modem, delivery=False):
    if skip_modem:
        need(*SKIPPED_MODEM[phase][:3])
        return
    need("Peer", phase, "ready")
    sample = EVENT.fullmatch(need("EventBlock", phase)[4])
    if int(sample[2], 16) & 0xB0 != (0xB0 if high else 0):
        raise ValueError("missing controlled modem transition at " + phase)
    if delivery:
        need("WM_COMMNOTIFY", phase + ",idle")
    need("GetCommEventMask", phase)
    if delivery:
        need("WM_COMMNOTIFY", phase + ",after-call")
    need("Prerequisite", phase, "1")


def notification_cases(need, available, skip_modem):
    disable = "target,disable,window=null,in=0,out=0"
    if available["enable"]:
        need("EnableNotification", "target,window=hidden,in=1,out=1")
        need("EnableNotification", disable)
    if available["notify"]:
        for rx, tx in THRESHOLDS:
            need("EnableCommNotification", "target,window=hidden,in={},out={}".format(rx, tx))
        need("EnableCommNotification", disable)
    need("SetCommEventMask", "peer-modem", "pointer")
    modem(need, "modem-low", False, skip_modem)
    modem(need, "modem-high", True, skip_modem)
    if not (available["notify"] or available["enable"]):
        return
    call = "EnableCommNotification" if available["notify"] else "EnableNotification"
    need(call, "delivery,rx=1,tx=1")
    for suffix in ("", "-rearm"):
        rx, tx = "receive" + suffix, "transmit" + suffix
        need("Peer", rx, "ready")
        need("WM_COMMNOTIFY", rx + ",idle")
        state(need, rx, rx=1)
        need("Prerequisite", rx, "1")
        need("reccom", rx)
        need("WM_COMMNOTIFY", rx + ",after-call")
        need("EscapeCommFunction", tx)
        need("sndcom", tx)
        need("sndcom", tx + ",second")
        state(need, tx, tx=2, hold=True)
        need("Prerequisite", tx, "1")
        release = tx + ",release"
        need("EscapeCommFunction", release)
        need("WM_COMMNOTIFY", tx + ",idle")
        state(need, release, tx=0, hold=False)
        need("WM_COMMNOTIFY", tx + ",after-call")
        need("Prerequisite", release, "1")
    modem(need, "event-low", False, skip_modem, delivery=True)
    modem(need, "event-high", True, skip_modem, delivery=True)
    need(call, "delivery,disable")


def serial_cases(need, available, skip_modem):
    need("SetCommState", "target,baseline", "0")
    need("Prerequisite", "baseline-installed", "1")
    state(need, "before-unget", rx=0)
    need("Prerequisite", "unget-empty", "1")
    need("reccom", "before-unget")
    need("UngetCommChar", "empty,byte=85")
    need("UngetCommChar", "occupied,byte=86")
    need("reccom", "while-user-unget-pending")
    need("ReadComm", "unget-user-byte")
    need("Peer", "dcb-data", "ready")
    state(need, "before-dcb-sweep", rx=1)
    need("Prerequisite", "dcb-queued", "1")
    for field, values, setup in DCB_FIELDS:
        for value in values:
            args = "target,field={},setup={},value={}".format(field, setup, value)
            need("SetCommState", args)
            need("GetCommState", args)
            need("SetCommState", args + ",restore")
    state(need, "after-dcb-sweep")
    need("reccom", "dcb-retained-data")

    need("EscapeCommFunction", "fill,SETXOFF")
    for n in range(16):
        need("sndcom", "fill,index={},byte=84".format(n))
    state(need, "tx-full-held", tx=16, hold=True)
    need("Prerequisite", "tx-full-held", "1")
    need("ctx", "held,byte=33")
    need("ctx", "held,byte=63")
    need("sndcom", "overflow,byte=84")
    state(need, "tx-overflow")
    state(need, "tx-error-cleared")
    need("FlushComm", "held,queue=0")
    need("EscapeCommFunction", "fill,SETXON")
    need("Peer", "rx-fill", "ready")
    state(need, "rx-full", rx=16)
    need("Prerequisite", "rx-full", "1")
    need("Peer", "rx-overflow", "ready")
    state(need, "rx-overflow")
    state(need, "rx-error-cleared")
    need("reccom", "rx-oldest-after-overflow")
    need("FlushComm", "rx-overflow,queue=1")

    if available["suspend"] and available["reactivate"]:
        need("Peer", "suspend-retained", "ready")
        state(need, "before-suspend", rx=1)
        need("Prerequisite", "suspend-queued", "1")
        need("SuspendOpenCommPorts", "one-open-port")
        need("Peer", "suspend-overrun", "ready")
        need("ReactivateOpenCommPorts", "one-open-port")
        state(need, "after-reactivate")
        need("reccom", "suspend-retained-data")
        state(need, "reactivate-error-cleared")
        need("FlushComm", "after-reactivate,queue=1")
    notification_cases(need, available, skip_modem)


def io_cases(need, phase, id_, available):
    for mask in MASKS:
        need("SetCommEventMask", phase + ",mask=" + mask)
        need("GetCommEventMask", phase + ",mask=" + mask)
    for code in ESCAPES:
        need("EscapeCommFunction", phase + ",function={}".format(code))
    for queue in range(-1, 3):
        need("FlushComm", phase + ",queue={}".format(queue))
    need("SetCommBreak", phase)
    need("ClearCommBreak", phase)
    for count in IO_COUNTS:
        need("WriteComm", phase + ",count={},data=41-repeat".format(count))
    for char in (128, 255):
        need("TransmitCommChar", phase + ",char={}".format(char))
    for char in (0, 255):
        need("UngetCommChar", phase + ",char={}".format(char))
    for count in IO_COUNTS:
        need("ReadComm", phase + ",count={}".format(count))
    if 0 <= id_ <= 255:
        for count in IO_COUNTS:
            args = phase + ",count={}".format(count)
            if available["write"]:
                need("CommWriteString", args + ",data=41-repeat")
            if available["read"]:
                need("ReadCommString", args)
    need("GetCommError", phase + ",status=null")
    if available["notify"]:
        need("EnableCommNotification", phase + ",window=null,in=-1,out=-1")
    if available["enable"] and 0 <= id_ <= 255:
        need("EnableNotification", phase + ",window=null,in=65535,out=65535")


def capture_cases(need, port, skip_no_queues=False, skip_modem=False, skip_bad_id=False):
    available = {name: need("GetProcAddress", args)[2] == "pointer"
                 for name, args in OPTIONAL.items()}
    serial = port.startswith("COM")
    port_id = int(port[3]) - 1 + (0 if serial else 128)
    if serial:
        direct_cases(need, skip_no_queues, skip_bad_id)
    for spec in BUILD_SPECS:
        need("BuildCommDCB", "spec=target" + spec)
    need("BuildCommDCB", "spec=BAD:9600,n,8,1")
    for name in BAD_NAMES:
        phase = "port=" + name
        if int(need("OpenComm", phase + ",rx=16,tx=16")[2]) >= 0:
            close_cases(need, "CloseComm", phase)
    for rx, tx in QUEUES:
        phase = "queue-test,rx={},tx={}".format(rx, tx)
        if int(need("OpenComm", "port=" + phase)[2]) >= 0:
            close_cases(need, "CloseComm", phase)
    if available["suspend"] and available["reactivate"]:
        need("SuspendOpenCommPorts", "no-open-port")
        need("ReactivateOpenCommPorts", "no-open-port")
    need("OpenComm", OPEN, str(port_id))
    duplicate = int(need("OpenComm", "port=duplicate,rx=16,tx=16")[2])
    if duplicate >= 0 and duplicate != port_id:
        close_cases(need, "CloseComm", "duplicate")
    need("GetCommState", "target,initial")
    if serial:
        serial_cases(need, available, skip_modem)
    io_cases(need, "target", port_id, available)
    state(need, "target,before-close")
    close_cases(need, "CloseComm", "target")
    need("OpenComm", "port=verify-close,rx=16,tx=16", str(port_id))
    close_cases(need, "CloseComm", "verify-close")
    need("Prerequisite", "cleanup", "1")
    for phase, id_ in [("closed-target", port_id)] + [("bad-id={}".format(i), i) for i in BAD_IDS]:
        need("GetCommState", phase)
        io_cases(need, phase, id_, available)
        need("CloseComm", phase)
    need(*END)


def validate_capture(rows):
    if not rows:
        raise ValueError("missing capture header")
    setup, driver = capture_header(rows[0])
    entries = iter(enumerate(rows[1:], 2))

    def need(call, args, result=None):
        line, fields = next(entries, (len(rows) + 1, None))
        if fields is None or fields[:2] != (call, args):
            raise ValueError("line {}: expected case {}/{}".format(line, call, args))
        validate_row(fields)
        if result is not None and fields[2] != result:
            raise ValueError("line {}: failed case {}/{}".format(line, call, args))
        return fields

    skipped = frozenset(fields for fields in rows if fields[0] == "Skipped")
    if SKIPPED_BAD_ID in skipped and (setup[:2] != BAD_ID_SETUP or driver[0] != "COMM.DRV"):
        raise ValueError("only a stock COMM.DRV capture in Windows 3.1 standard mode skips bad-id")
    capture_cases(need, setup[2], SKIPPED_NO_QUEUES in skipped,
                  any(fields in skipped for fields in SKIPPED_MODEM.values()),
                  SKIPPED_BAD_ID in skipped)
    extra = next(entries, None)
    if extra:
        raise ValueError("line {}: unexpected case".format(extra[0]))
    return setup, driver, skipped


def validate_pair(baseline, candidate, allow_same_driver=False):
    setup, stock, stock_skip = baseline
    other_setup, rdc, rdc_skip = candidate
    if setup != other_setup:
        raise ValueError("Windows version, mode and target port must match")
    # Each capture's ordered cases already require event skips only when
    # it uses NOMODEM and reaches notification delivery. Only a stock
    # capture can skip bad-id (validate_capture).
    if (stock_skip ^ rdc_skip) - SKIPPED_EVENTS - (stock_skip & {SKIPPED_BAD_ID}):
        raise ValueError("captures must agree on skipped cases")
    same = stock == rdc
    if allow_same_driver and same:
        return
    if stock[0] == rdc[0] or stock[1] == rdc[1]:
        raise ValueError("captures identify the same COMM driver")
    if (stock[0], rdc[0]) != ("COMM.DRV", "RDCUCOMM.DRV"):
        raise ValueError("expected stock COMM.DRV followed by RDCUCOMM.DRV")


class Allowances(dict):
    """each allowed (baseline, candidate) pair's reason; scopes holds the scope of
    the pairs whose entry names one"""

    def __init__(self):
        super().__init__()
        self.scopes = {}


def read_scope(entry, index):
    scope = {}
    for key in entry.keys() & SCOPES.keys():
        values = entry[key]
        if (not isinstance(values, list) or not values
                or not all(isinstance(v, str) and SCOPES[key].fullmatch(v) for v in values)
                or len(set(values)) != len(values)):
            raise ValueError("allowance {} needs a list of distinct {} or no {} key".format(
                index, key, key))
        scope[key] = frozenset(values)
    return scope


def in_scope(scope, setup, device=None):
    """whether a capture's (version, mode, port) and the device behind RDC's port are
    within an allowance's scope; with no setup only an unscoped allowance applies, and
    with no device none that names one"""
    if not scope:
        return True
    if setup is None:
        return False
    version, mode, port = setup
    return (version in scope.get("versions", (version,)) and mode in scope.get("modes", (mode,))
            and port[:3] in scope.get("ports", (port[:3],))
            and device in scope.get("devices", (device,)))


def scope_text(scope):
    return "; ".join("{} {}".format(key, ",".join(sorted(scope[key])))
                     for key in SCOPES if key in scope)


def read_allowances(stream):
    entries = json.load(stream)
    if not isinstance(entries, list):
        raise ValueError("allowance file must contain a list")
    allowed = Allowances()
    for index, entry in enumerate(entries, 1):
        if (not isinstance(entry, dict) or not {"baseline", "candidate", "reason"} <= entry.keys()
                or entry.keys() - {"baseline", "candidate", "reason"} - SCOPES.keys()):
            raise ValueError("allowance {} needs baseline, candidate and reason, and only {}"
                             " as scope keys".format(index, ", ".join(SCOPES)))
        reason = entry["reason"]
        if not isinstance(reason, str) or not reason.strip():
            raise ValueError("allowance {} needs a reason".format(index))
        pair = []
        for side in ("baseline", "candidate"):
            text = entry[side]
            if text is not None and not isinstance(text, str):
                raise ValueError("allowance {} needs a row or null for {}".format(index, side))
            pair.append(row(text) if text is not None else None)
        before, after = pair
        if (before == after or (before and after and before[:2] != after[:2])
                or tuple(pair) in allowed):
            raise ValueError("allowance {} is identical, mismatched or repeated".format(index))
        allowed[tuple(pair)] = reason
        scope = read_scope(entry, index)
        if scope:
            allowed.scopes[tuple(pair)] = scope
    return allowed


def differences(baseline, candidate):
    # Align by call and arguments so one missing call does not shift all later
    # results. A call with different inputs is a removal and an addition.
    align = SequenceMatcher(None, [r[:2] for r in baseline],
                            [r[:2] for r in candidate], autojunk=False)
    for op, first, last, start, stop in align.get_opcodes():
        if op == "equal":
            for left, right in zip(range(first, last), range(start, stop)):
                if baseline[left] != candidate[right]:
                    yield left + 2, right + 2, baseline[left], candidate[right]
        else:
            for left in range(first, last):
                yield left + 2, None, baseline[left], None
            for right in range(start, stop):
                yield None, right + 2, None, candidate[right]


def compare(baseline, candidate, allowed, out, setup=None, device=None):
    """setup is the captures' (version, mode, port) and device the one behind RDC's
    port, which no capture names: a scoped allowance applies only within its scope, and an LPT target's initial DCB is not compared"""
    port = setup[2] if setup else None
    scopes = getattr(allowed, "scopes", {})
    if SKIPPED_NO_QUEUES in baseline and SKIPPED_NO_QUEUES in candidate:
        print("Unmeasured case: no-queues (SAFE)", file=out)
    bad_id = SKIPPED_BAD_ID in baseline and SKIPPED_BAD_ID not in candidate
    if SKIPPED_BAD_ID in baseline:
        print("Unmeasured case: bad-id (NOBADID, the stock driver faults on it)", file=out)
    lpt = port is not None and port.startswith("LPT")
    if lpt:
        print("Unmeasured case: the DCB of GetCommState target,initial (an LPT DCB is"
              " uninitialized until the first SetCommState; its return is compared)", file=out)
    for phase, fields in SKIPPED_MODEM.items():
        stock_skipped, rdc_skipped = fields in baseline, fields in candidate
        if stock_skipped and rdc_skipped:
            print("Unmeasured case: {} (no modem-line peer)".format(phase), file=out)
        elif fields in SKIPPED_EVENTS and (stock_skipped or rdc_skipped):
            driver = "RDC" if stock_skipped else "stock"
            print("Unmeasured case: {} (no modem-line peer, {} driver lacks a notification entry)"
                  .format(phase, driver), file=out)
    unexpected = 0
    for left, right, before, after in differences(baseline, candidate):
        if before in SKIPPED_EVENTS or after in SKIPPED_EVENTS:
            continue
        if bad_id and (before == SKIPPED_BAD_ID or after and after[:2] in BAD_ID_ROWS):
            continue
        if (lpt and before and after and before[:2] == LPT_INITIAL
                and before[:4] == after[:4]):
            continue
        reason = allowed.get((before, after))
        scope = scopes.get((before, after))
        if reason and not in_scope(scope, setup, device):
            print("Unexpected difference (its allowance applies to {}, not {})".format(
                scope_text(scope), "this capture" if setup is None else
                "Windows {} {} mode {}, device {}".format(*setup, device or "not named")), file=out)
            reason = None
        elif reason:
            print("Allowed: " + reason, file=out)
        else:
            print("Unexpected difference", file=out)
        if before:
            print("- baseline:{}\t{}".format(left, "\t".join(before)), file=out)
        if after:
            print("+ candidate:{}\t{}".format(right, "\t".join(after)), file=out)
        if not reason:
            unexpected += 1
    if not unexpected:
        print("No unexpected COMM differences", file=out)
    return int(unexpected != 0)


def probe_array(source, name, rows=False):
    """Read a static case table in the probe's C source, preserving its order."""
    initializer = re.search(r"\b" + re.escape(name) + r"\[\](?:\[2\])?\s*=\s*\{(.*?)\};",
                            source, re.S)
    if not initializer:
        raise AssertionError("missing probe table " + name)
    values = initializer[1].strip()
    if rows:
        return re.findall(r"\{\s*([^{}]+)\}", values)
    # A quoted BuildCommDCB spec contains commas of its own.
    return re.findall(r'"[^"]*"|[^",\s][^,]*', values)


def probe_printer_fixture(source, need):
    """Emit a complete LPT1 path with no optional exports and successful cleanup."""
    def strings(name):
        return [item[1:-1] for item in probe_array(source, name)]

    byte_count = re.search(r"^#define BYTE_COUNT (\d+)$", source, re.M)
    symbols = {
        "BYTE_COUNT": int(byte_count[1]),
        "EV_RXCHAR": 0x0001, "EV_TXEMPTY": 0x0004, "EV_ERR": 0x0080,
        "SETXOFF": 1, "SETXON": 2, "SETRTS": 3, "CLRRTS": 4,
        "SETDTR": 5, "CLRDTR": 6, "RESETDEV": 7,
        "GETMAXLPT": 8, "GETMAXCOM": 9, "GETBASEIRQ": 10,
    }

    def number(expression):
        value = 0
        for token in expression.split("|"):
            token = token.strip()
            value |= symbols[token] if token in symbols else int(token, 0)
        return value

    masks = ["{:04X}".format(number(item)) for item in probe_array(source, "masks")]
    escapes = [number(item) for item in probe_array(source, "escapes")]
    counts = [number(item) for item in probe_array(source, "counts")]

    def io(phase):
        for mask in masks:
            need("SetCommEventMask", phase + ",mask=" + mask)
            need("GetCommEventMask", phase + ",mask=" + mask)
        for escape in escapes:
            need("EscapeCommFunction", "{},function={}".format(phase, escape))
        for queue in (-1, 0, 1, 2):
            need("FlushComm", "{},queue={}".format(phase, queue))
        need("SetCommBreak", phase)
        need("ClearCommBreak", phase)
        for count in counts:
            need("WriteComm", "{},count={},data=41-repeat".format(phase, count))
        need("TransmitCommChar", phase + ",char=128")
        need("TransmitCommChar", phase + ",char=255")
        need("UngetCommChar", phase + ",char=0")
        need("UngetCommChar", phase + ",char=255")
        for count in counts:
            need("ReadComm", "{},count={}".format(phase, count))
        need("GetCommError", phase + ",status=null")

    for module, name, ordinal in re.findall(
            r'\boptional\(\w+, "([^"]+)", "([^"]+)", (\d+)\);', source):
        need("GetProcAddress", "{},name={},ordinal={}".format(module, name, ordinal))
    for spec in strings("settings"):
        need("BuildCommDCB", "spec=target" + spec)
    need("BuildCommDCB", "spec=BAD:9600,n,8,1")
    for name in strings("bad_names"):
        need("OpenComm", "port={},rx=16,tx=16".format(name or "<empty>"))
    for pair in probe_array(source, "queues", rows=True):
        rx, tx = (number(item) for item in pair.split(","))
        need("OpenComm", "port=queue-test,rx={},tx={}".format(rx, tx))
    need("OpenComm", "port=target,rx=16,tx=16", "128")
    need("OpenComm", "port=duplicate,rx=16,tx=16")
    need("GetCommState", "target,initial")
    io("target")
    need("GetCommError", "target,before-close")
    need("CloseComm", "target")
    need("OpenComm", "port=verify-close,rx=16,tx=16", "128")
    need("CloseComm", "verify-close")
    need("Prerequisite", "cleanup", "1")
    bad_ids = [number(item) for item in probe_array(source, "bad_ids")]
    for phase in ["closed-target"] + ["bad-id={}".format(id_) for id_ in bad_ids]:
        need("GetCommState", phase)
        io(phase)
        need("CloseComm", phase)
    need("GetCommError", "final,id=256,status=null")


def probe_dcb_rows(source):
    """Expand the probe's FIELD invocations into their three ordered answers."""
    for field, array, setup in re.findall(r"^\s+FIELD\((\w+), (\w+), (.*)\)$", source, re.M):
        for item in probe_array(source, array):
            args = "target,field={},setup={},value={}".format(field, setup, int(item, 0))
            yield "SetCommState", args
            yield "GetCommState", args
            yield "SetCommState", args + ",restore"


def parse_command_file(data):
    """Model the probe's first-line read and command parser."""
    line = re.split(rb"[\r\n\x1a]", data, maxsplit=1)[0]
    if len(line) > 255 or b"\0" in line:
        return None
    words = re.split(rb"[ \t]+", line.strip(b" \t"))
    if len(words) < 2:
        return None
    port, path, *options = words
    flags = frozenset(options)
    if (not re.fullmatch(rb"COM[1-9]|LPT[1-3]", port) or len(path) > 127
            or len(flags) != len(options)
            or not flags <= {b"SAFE", b"NOMODEM", b"PEERLOG", b"NOBADID"}):
        return None
    return port, path, flags


def check_command_file(probe):
    command = probe.split("static int read_command(", 1)[1]
    command, reader = command.split("static int read_command_file(", 1)
    reader, entry = reader.split("int PASCAL WinMain(", 1)
    assert r'_lopen("C:\\RDCU\\CMT.ARG", OF_READ | OF_SHARE_DENY_NONE)' in reader
    assert r"!count || (count == 1 && (ch == '\r' || ch == '\n' || ch == 0x1a))" in reader
    assert "char line[256], ch;" in reader
    assert "count != 1 || !ch || length == sizeof(line) - 1" in reader
    assert "ok = read_command(line, port, path, flags);" in reader
    assert "next_word(&command, path, 128)" in command
    assert "while (*command)" in command
    assert "next_word(&command, option, sizeof(option))" in command
    assert 'if (strcmp(option, "SAFE") == 0)' in command
    assert 'else if (strcmp(option, "NOMODEM") == 0)' in command
    assert 'else if (strcmp(option, "PEERLOG") == 0)' in command
    assert 'else if (strcmp(option, "NOBADID") == 0)' in command
    assert "if (*flags & flag)" in command
    assert "*flags |= flag;" in command
    assert "return strlen(port) == 4" in command
    assert 'strncmp(port, "COM", 3) == 0 && port[3] >= \'1\' && port[3] <= \'9\'' in command
    assert 'strncmp(port, "LPT", 3) == 0 && port[3] >= \'1\' && port[3] <= \'3\'' in command
    assert ("skip_spaces(&args);\n"
            "    ok = *args ? read_command(command, port, path, &flags) : read_command_file(port, path, &flags);") in entry

    good = b"COM1 STOCK.TXT"
    accepted = (b"COM1", b"STOCK.TXT", frozenset())
    safe = (*accepted[:2], frozenset({b"SAFE"}))
    nomodem = (*accepted[:2], frozenset({b"NOMODEM"}))
    peerlog = (*accepted[:2], frozenset({b"PEERLOG"}))
    both = (*accepted[:2], safe[2] | nomodem[2])
    all_flags = (*accepted[:2], both[2] | peerlog[2])
    for name, data, expected in (
        ("empty", b"", None),
        ("EOF", good, accepted),
        ("CRLF", good + b"\r\nLPT4 BAD.TXT", accepted),
        ("LF", good + b"\nLPT4 BAD.TXT", accepted),
        ("Ctrl-Z", good + b"\x1aLPT4 BAD.TXT", accepted),
        ("line limit", good.ljust(255) + b"\x1a", accepted),
        ("over-long line", good.ljust(256) + b"\x1a", None),
        ("bad port", b"COM0 STOCK.TXT", None),
        ("printer port", b"\tLPT3\tPRINT.TXT ", (b"LPT3", b"PRINT.TXT", frozenset())),
        ("over-long path", b"COM1 " + b"A" * 128, None),
        ("trailing word", good + b" EXTRA", None),
        ("SAFE", good + b" \tSAFE \t\r\n", safe),
        ("NOMODEM", good + b" NOMODEM", nomodem),
        ("SAFE and NOMODEM", good + b" SAFE NOMODEM", both),
        ("NOMODEM and SAFE", good + b" NOMODEM\tSAFE", both),
        ("PEERLOG", good + b" PEERLOG\x1a", peerlog),
        ("NOBADID", good + b" SAFE NOBADID", (*accepted[:2], frozenset({b"SAFE", b"NOBADID"}))),
        ("duplicate NOBADID", good + b" NOBADID NOBADID", None),
        ("lowercase nobadid", good + b" nobadid", None),
        ("all comparison options", good + b" SAFE PEERLOG NOMODEM", all_flags),
        ("PEERLOG first", good + b" PEERLOG NOMODEM SAFE", all_flags),
        ("duplicate SAFE", good + b" SAFE SAFE", None),
        ("duplicate NOMODEM", good + b" NOMODEM NOMODEM", None),
        ("duplicate PEERLOG", good + b" PEERLOG PEERLOG", None),
        ("duplicate option after three words", good + b" SAFE NOMODEM PEERLOG SAFE", None),
        ("lowercase peerlog", good + b" peerlog", None),
        ("trailing word after PEERLOG", good + b" PEERLOG EXTRA", None),
        ("lowercase nomodem", good + b" nomodem", None),
        ("trailing word after NOMODEM", good + b" NOMODEM EXTRA", None),
        ("lowercase safe", good + b" safe", None),
        ("over-long option", good + b" SAFETY", None),
        ("trailing word after SAFE", good + b" SAFE EXTRA", None),
        ("embedded NUL", good + b"\0", None),
    ):
        assert parse_command_file(data) == expected, name


FIXTURE_DCB = ",".join(name + ("=000003000000000" if limit is None else "=165")
                       for name, limit in DCB_OUTPUT)
FIXTURE_STATES = {
    "replace-before": "status=08,in=1,out=1",
    "before-dcb-sweep": "status=00,in=1,out=0",
    "tx-full-held": "status=08,in=0,out=16",
    "rx-full": "status=00,in=16,out=0",
    "before-suspend": "status=00,in=1,out=0",
    "receive": "status=00,in=1,out=0",
    "receive-rearm": "status=00,in=1,out=0",
    "transmit": "status=08,in=0,out=2",
    "transmit-rearm": "status=08,in=0,out=2",
}


def fixture(port, image, fingerprint, exports=(), results=None, emit=None,
            skip_no_queues=False, skip_modem=False, version="3.10", mode="standard",
            skip_bad_id=False):
    """A synthetic capture in the probe's case order, for the self-tests here and in
    commrun.py: each case succeeds unless results gives its return"""
    rows = [("Capture", "version={},mode={},port={}".format(version, mode, port),
             "2", "-", "file={},fnv1a={}".format(image, fingerprint))]
    results = results or {}

    def need(call, args, expected=None):
        result, error, output = expected or "0", "-", "-"
        if call == "GetProcAddress":
            result = "pointer" if args in exports else "null"
        elif call in ("BuildCommDCB", "GetCommState", "inicom"):
            output = FIXTURE_DCB
            if call == "inicom" and args != "valid":
                result = "-1"
        elif call == "OpenComm" and expected is None:
            result = "-1"
        elif call == "GetCommError":
            error = "0000"
            if not args.endswith(",status=null"):
                output = FIXTURE_STATES.get(args, "status=00,in=0,out=0")
        elif call in ("ReadComm", "ReadCommString"):
            count = 1 if args == "unget-user-byte" else int(args.rsplit("=", 1)[1])
            output = "A5" * count or "-"
        elif call == "SetCommEventMask":
            result = expected or "null"
        elif call == "EventBlock":
            result = "pointer"
            output = "event=0000,modem=" + ("B0" if args.endswith("high") else "00")
        elif call == "QueueBuffers":
            result, output = "sample", "oldrx=4F,newrx=4E,oldtx=54,newtx=56"
        elif call == "WM_COMMNOTIFY":
            result, output = "sample", "rx=0,tx=0,event=0,other=0"
        elif call in ("SuspendOpenCommPorts", "ReactivateOpenCommPorts"):
            result = "void"
        fields = call, args, results.get((call, args), result), error, output
        rows.append(fields)
        return fields

    if emit is None:
        capture_cases(need, port, skip_no_queues, skip_modem, skip_bad_id)
    else:
        emit(need)
    return read_answers(StringIO("".join("\t".join(r) + "\r\n" for r in rows)))


def within(scope):
    """a (version, mode, port) inside an allowance's scope"""
    return (min(scope.get("versions", {"3.10"})), min(scope.get("modes", {"standard"})),
            min(scope.get("ports", {"COM"})) + "1")


def device_in(scope):
    """a device inside an allowance's scope"""
    return min(scope.get("devices", {"ftdi"}))


def outside(scope):
    """for each scope key, the setups that differ from within(scope) only in a value the
    key does not name"""
    base = within(scope)
    values = {"versions": ("3.00", "3.10"), "modes": ("real", "standard", "enhanced"),
              "ports": ("COM", "LPT")}
    for index, key in enumerate(("versions", "modes", "ports")):
        for value in values[key]:
            if key in scope and value not in scope[key]:
                setup = list(base)
                setup[index] = value + "1" if key == "ports" else value
                yield tuple(setup)


def self_test():
    opened = "OpenComm\tport=target,rx=16,tx=16\t0\t-\t-\n"
    read = "ReadComm\ttarget,count=1\t1\t0000\t41\n"
    end = "\t".join(END + ("-1", "FFFF", "-")) + "\n"
    original = opened + read + end
    baseline = read_answers(StringIO(original))
    changes = (
        (original, 0, "No unexpected"),
        (original.replace("\t1\t0000", "\t0\t0000"), 1, "Unexpected"),
        (original.replace("\t0000\t41", "\t0001\t41"), 1, "Unexpected"),
        (original.replace("\t41\n", "\t42\n"), 1, "Unexpected"),
        (original.replace("count=1", "count=2"), 1, "Unexpected"),
        (opened + end, 1, "Unexpected"),
        (original.replace(end, read.replace("count=1", "count=2") + end), 1, "Unexpected"),
        (read + opened + end, 1, "Unexpected"),
    )
    for text, expected, phrase in changes:
        out = StringIO()
        rc = compare(baseline, read_answers(StringIO(text)), {}, out)
        if rc != expected or phrase not in out.getvalue():
            raise AssertionError("comparison did not report the expected result")
    changed = read.replace("\t41\n", "\t42\n")
    allowed = read_allowances(StringIO(json.dumps([
        {"baseline": read.rstrip("\n"), "candidate": changed.rstrip("\n"),
         "reason": "fixture byte"},
        {"baseline": read.rstrip("\n"), "candidate": None, "reason": "fixture removal"},
    ])))
    for text, expected, phrase in (
        (opened + changed + end, 0, "Allowed: fixture byte"),
        (opened + end, 0, "Allowed: fixture removal"),
        (opened + changed.replace("\t42\n", "\t43\n") + end, 1, "Unexpected"),
    ):
        out = StringIO()
        rc = compare(baseline, read_answers(StringIO(text)), allowed, out)
        if rc != expected or phrase not in out.getvalue():
            raise AssertionError("allowance did not match the expected change")
    # Check an actual residue allowance alongside an error on the same API.
    with ALLOW.open(encoding="ascii") as stream:
        windows30 = read_allowances(stream)
    escape = ("EscapeCommFunction", "target,function=0", "66584576", "-", "-")
    matching = escape[:2] + ("0", "-", "-")
    unrelated = ("EscapeCommFunction", "target,function=1", "66584576", "-", "-")
    regression = unrelated[:2] + ("1", "-", "-")
    out = StringIO()
    assert (escape, matching) in windows30
    assert compare([escape, unrelated], [matching, regression], windows30, out) == 1
    assert out.getvalue().count("Allowed: ") == 1
    assert out.getvalue().count("Unexpected difference") == 1

    # Both direct INICOM exceptions and the skipped close are exact rows.
    direct_dcb = ("id=0,baud=9600,bits=8,parity=0,stop=0,rls=0,cts=0,dsr=0,"
                  "flags=100000000000000,xon=17,xoff=19,xonlim=4,xofflim=4,"
                  "pe=0,eof=0,evt=0,delay=0")
    no_queues = ("inicom", "no-queues", "0", "-", direct_dcb)
    no_close = ("trmcom", "no-queues", "0", "-", "-")
    already_open = ("inicom", "already-open", "0", "-", direct_dcb)
    before = [no_queues, no_close, already_open]
    after = [no_queues[:2] + ("-4", "-", direct_dcb),
             already_open[:2] + ("-2", "-", direct_dcb)]
    out = StringIO()
    assert compare(before, after, windows30, out) == 0
    assert out.getvalue().count("Allowed: ") == 3
    for index in range(len(after)):
        changed = after.copy()
        changed[index] = changed[index][:2] + ("-5", "-", direct_dcb)
        out = StringIO()
        assert compare(before, changed, windows30, out) == 1
        assert out.getvalue().count("Allowed: ") == 2
        assert out.getvalue().count("Unexpected difference") == 1
    out = StringIO()
    wrong_close = no_close[:2] + ("-1", "-", "-")
    assert compare(before, [after[0], wrong_close, after[1]], windows30, out) == 1
    assert out.getvalue().count("Allowed: ") == 2
    assert out.getvalue().count("Unexpected difference") == 1

    for text in (original.rstrip("\n"), original.replace("0000", "bad"),
                 opened + read + read + end):
        try:
            read_answers(StringIO(text))
        except ValueError:
            continue
        raise AssertionError("incomplete, malformed or duplicate answer was accepted")
    try:
        read_allowances(StringIO(json.dumps([
            {"baseline": read.rstrip("\n"), "candidate": None, "reason": " "}
        ])))
    except ValueError:
        pass
    else:
        raise AssertionError("allowance without a reason was accepted")

    validation_cases = 0

    def checked(action):
        nonlocal validation_cases
        action()
        validation_cases += 1

    def rejected(action):
        nonlocal validation_cases
        try:
            action()
        except ValueError:
            validation_cases += 1
            return
        raise AssertionError("invalid capture or driver pair was accepted")

    probe = (Path(__file__).resolve().parents[2] / "src/wintools/rdcucmt.c").read_text(encoding="ascii")
    check_command_file(probe)
    stock_rows = fixture("LPT1", "COMM.DRV", "11111111",
                         emit=lambda need: probe_printer_fixture(probe, need))
    checked(lambda: validate_capture(stock_rows))
    first_spec = next(i for i, fields in enumerate(stock_rows) if fields[0] == "BuildCommDCB")
    reordered = stock_rows.copy()
    reordered[first_spec:first_spec + 2] = reversed(reordered[first_spec:first_spec + 2])
    rejected(lambda: validate_capture(reordered))

    rdc_rows = fixture("LPT1", "RDCUCOMM.DRV", "22222222")
    stock = validate_capture(stock_rows)
    rdc = validate_capture(rdc_rows)
    checked(lambda: validate_pair(stock, rdc))
    checked(lambda: validate_pair(rdc, rdc, allow_same_driver=True))
    rejected(lambda: validate_pair(rdc, rdc))
    rejected(lambda: validate_pair(rdc, stock))
    rejected(lambda: validate_pair(stock, (rdc[0], ("RDCUCOMM.DRV", stock[1][1]), rdc[2])))
    rejected(lambda: validate_pair(stock, (("3.00", "standard", "LPT1"), rdc[1], rdc[2])))
    rejected(lambda: validate_pair(stock, (("3.10", "real", "LPT1"), rdc[1], rdc[2])))
    rejected(lambda: validate_pair(stock, (("3.10", "standard", "LPT2"), rdc[1], rdc[2])))
    rejected(lambda: validate_capture(stock_rows[-1:]))
    rejected(lambda: validate_capture(stock_rows[:-1]))
    rejected(lambda: validate_capture(stock_rows + [stock_rows[-1]]))

    exports = OPTIONAL.values()
    serial = fixture("COM1", "COMM.DRV", "11111111", exports)
    checked(lambda: validate_capture(serial))
    checked(lambda: validate_capture(fixture("COM9", "COMM.DRV", "11111111", [OPTIONAL["enable"]])))
    checked(lambda: validate_capture(fixture("COM1", "COMM.DRV", "11111111")))
    close = ("CloseComm", "target")
    timeout = fixture("COM1", "RDCUCOMM.DRV", "22222222", exports, {
        close: "-2", ("CloseComm", "verify-close"): "-2",
        ("inicom", "baud"): "0", ("trmcom", "baud"): "-2",
    })
    checked(lambda: validate_pair(validate_capture(serial), validate_capture(timeout)))
    checked(lambda: validate_capture(fixture("LPT1", "RDCUCOMM.DRV", "22222222",
                                             results={close: "-1", (close[0], "target,retry"): "-2"})))

    def replace(rows, key, index, value):
        return [r[:index] + (value,) + r[index + 1:] if r[:2] == key else r for r in rows]

    def omit(rows, call, args=None):
        remaining = [r for r in rows if not (r[0] == call and (args is None or r[1] == args))]
        assert len(remaining) < len(rows)
        rejected(lambda: validate_capture(remaining))

    safe_stock = fixture("COM1", "COMM.DRV", "11111111", exports, skip_no_queues=True)
    safe_rdc = fixture("COM1", "RDCUCOMM.DRV", "22222222", exports, skip_no_queues=True)
    left, right = validate_capture(safe_stock), validate_capture(safe_rdc)
    checked(lambda: validate_pair(left, right))
    rejected(lambda: validate_pair(left, validate_capture(timeout)))
    rejected(lambda: validate_pair(validate_capture(serial), right))
    out = StringIO()
    assert compare(safe_stock[1:], safe_rdc[1:], {}, out) == 0
    assert "Unmeasured case: no-queues (SAFE)" in out.getvalue()
    skip_index = safe_stock.index(SKIPPED_NO_QUEUES)
    rejected(lambda: validate_capture(safe_stock[:skip_index] + safe_stock[skip_index + 1:]))
    rejected(lambda: validate_capture(safe_stock[:skip_index] + safe_stock[skip_index + 1:]
                                      + [SKIPPED_NO_QUEUES]))
    rejected(lambda: validate_capture(safe_stock[:skip_index] + [serial[skip_index]]
                                      + safe_stock[skip_index:]))
    rejected(lambda: read_answers(StringIO("Skipped\tno-queues\tsafe\t0000\t-\n")))
    checked(lambda: validate_capture(fixture("COM1", "COMM.DRV", "11111111", exports,
                                             results={("inicom", "no-queues"): "0"})))

    nomodem_stock = fixture("COM1", "COMM.DRV", "11111111", exports, skip_modem=True)
    nomodem_rdc = fixture("COM1", "RDCUCOMM.DRV", "22222222", exports, skip_modem=True)
    both_stock = fixture("COM1", "COMM.DRV", "11111111", exports,
                         skip_no_queues=True, skip_modem=True)
    both_rdc = fixture("COM1", "RDCUCOMM.DRV", "22222222", exports,
                       skip_no_queues=True, skip_modem=True)
    checked(lambda: validate_pair(validate_capture(nomodem_stock), validate_capture(nomodem_rdc)))
    checked(lambda: validate_pair(validate_capture(both_stock), validate_capture(both_rdc)))
    rejected(lambda: validate_pair(validate_capture(nomodem_stock), validate_capture(timeout)))
    rejected(lambda: validate_pair(validate_capture(serial), validate_capture(nomodem_rdc)))
    rejected(lambda: validate_pair(validate_capture(safe_stock), validate_capture(both_rdc)))
    out = StringIO()
    assert compare(both_stock[1:], both_rdc[1:], {}, out) == 0
    assert out.getvalue().splitlines() == (
        ["Unmeasured case: no-queues (SAFE)"]
        + ["Unmeasured case: {} (no modem-line peer)".format(phase) for phase in SKIPPED_MODEM]
        + ["No unexpected COMM differences"])
    for phase, skipped in SKIPPED_MODEM.items():
        index = nomodem_stock.index(skipped)
        omit(nomodem_stock, "Skipped", phase)
        rejected(lambda: validate_capture(nomodem_stock[:index] + nomodem_stock[index + 1:]
                                          + [skipped]))
        rejected(lambda: validate_capture(nomodem_stock[:index]
                                          + [("Peer", phase, "ready", "-", "-")]
                                          + nomodem_stock[index:]))
    omit(nomodem_stock, "Peer", "receive")
    omit(nomodem_stock, "WM_COMMNOTIFY", "transmit-rearm,after-call")
    rejected(lambda: validate_capture(stock_rows[:-1] + [SKIPPED_MODEM["modem-low"], stock_rows[-1]]))
    rejected(lambda: read_answers(StringIO("Skipped\tmodem-low\tnomodem\t0000\t-\n")))
    rejected(lambda: read_answers(StringIO("Skipped\treceive\tnomodem\t-\t-\n")))
    no_notify_stock = fixture("COM1", "COMM.DRV", "11111111", skip_modem=True)
    no_notify_rdc = fixture("COM1", "RDCUCOMM.DRV", "22222222", skip_modem=True)
    checked(lambda: validate_pair(validate_capture(no_notify_stock), validate_capture(no_notify_rdc)))
    stock_exports = [OPTIONAL["suspend"], OPTIONAL["reactivate"]]
    rdc_exports = [*stock_exports, OPTIONAL["write"], OPTIONAL["read"], OPTIONAL["enable"]]
    stock_w30 = fixture("COM1", "COMM.DRV", "11111111", stock_exports,
                        skip_modem=True, version="3.00")
    rdc_w30 = fixture("COM1", "RDCUCOMM.DRV", "22222222", rdc_exports,
                      skip_modem=True, version="3.00")
    checked(lambda: validate_pair(validate_capture(stock_w30), validate_capture(rdc_w30)))
    out = StringIO()
    assert compare(stock_w30[1:], rdc_w30[1:], {}, out) == 1
    report = out.getvalue()
    assert report.splitlines()[:4] == [
        "Unmeasured case: modem-low (no modem-line peer)",
        "Unmeasured case: modem-high (no modem-line peer)",
        "Unmeasured case: event-low (no modem-line peer, stock driver lacks a notification entry)",
        "Unmeasured case: event-high (no modem-line peer, stock driver lacks a notification entry)",
    ]
    assert "Skipped\t" not in report
    assert "\tEnableNotification\tdelivery,rx=1,tx=1\t" in report
    after_modem = stock_w30.index(SKIPPED_MODEM["modem-high"]) + 1
    for phase in ("event-low", "event-high"):
        omit(rdc_w30, "Skipped", phase)
        rejected(lambda: validate_capture(stock_w30[:after_modem] + [SKIPPED_MODEM[phase]]
                                          + stock_w30[after_modem:]))
    for phase in ("modem-low", "modem-high"):
        omit(stock_w30, "Skipped", phase)
        omit(rdc_w30, "Skipped", phase)

    for key in (("ReadComm", "target,count=64"), close,
                ("Prerequisite", "cleanup"), ("OpenComm", "port=<empty>,rx=16,tx=16"),
                ("BuildCommDCB", "spec=target:110,e,5,1.5")):
        omit(stock_rows, *key)
    for call in ("TransmitCommChar", "UngetCommChar", "EscapeCommFunction"):
        omit(stock_rows, call)
    for key in (("GetCommError", "before-dcb-sweep"), ("GetCommError", "tx-full-held"),
                ("EventBlock", "modem-low"), ("WM_COMMNOTIFY", "receive-rearm,idle"),
                ("ReadCommString", "bad-id=255,count=8"),
                ("sndcom", "transmit,second"), ("sndcom", "transmit-rearm,second"),
                ("GetCommError", "transmit,release"), ("GetCommError", "transmit-rearm,release")):
        omit(serial, *key)
    omit(timeout, "OpenComm", "port=verify-close,rx=16,tx=16")
    omit(timeout, "setque", "byte-size")

    for key, column, wrong in (
        (("OpenComm", OPEN), 2, "-1"),
        (("TransmitCommChar", "target,char=128"), 2, "pointer"),
        (("GetCommState", "target,initial"), 4, "-"),
        (("BuildCommDCB", "spec=target:9600,n,8,1"), 4, "-"),
        (("inicom", "baud"), 4, "-"),
        (("ReadComm", "target,count=8"), 4, "-"),
        (("ReadComm", "target,count=8"), 4, "A5"),
        (("ReadCommString", "target,count=8"), 4, "-"),
        (("GetCommError", "target,before-close"), 3, "0001"),
        (("EventBlock", "modem-low"), 4, "event=0000,modem=B0"),
        (("GetCommError", "transmit"), 4, "status=08,in=0,out=1"),
        (("GetCommError", "transmit-rearm"), 4, "status=00,in=0,out=2"),
        (("GetCommError", "transmit,release"), 4, "status=00,in=0,out=1"),
        (("GetCommError", "transmit-rearm,release"), 4, "status=08,in=0,out=0"),
    ):
        assert any(r[:2] == key for r in serial)
        rejected(lambda: validate_capture(replace(serial, key, column, wrong)))
    expected = "target,field=BaudRate,setup=(void)0,value=2"
    substitute = expected[:-1] + "1"
    substituted = [tuple(field.replace(expected, substitute) if i == 1 else field
                         for i, field in enumerate(r)) for r in serial]
    rejected(lambda: validate_capture(substituted))

    # A failed read still emits the buffer and a valid result reaches comparison.
    key = ("ReadComm", "target,count=8")
    different = replace(serial, key, 2, "-1")
    checked(lambda: validate_capture(different))
    assert compare(serial[1:], different[1:], {}, StringIO()) == 1

    # The stock-only bad-id skip: a stock Windows 3.1 standard-mode capture may skip
    # INICOM with a bad id, and RDC's measured answer and its close are unmeasured.
    bad_stock = fixture("COM1", "COMM.DRV", "11111111", exports,
                        skip_no_queues=True, skip_bad_id=True)
    bad_rdc = fixture("COM1", "RDCUCOMM.DRV", "22222222", exports, skip_no_queues=True)
    checked(lambda: validate_pair(validate_capture(bad_stock), validate_capture(bad_rdc)))
    checked(lambda: validate_pair(validate_capture(bad_stock), validate_capture(bad_stock),
                                  allow_same_driver=True))
    out = StringIO()
    assert compare(bad_stock[1:], bad_rdc[1:], {}, out, ("3.10", "standard", "COM1")) == 0
    assert out.getvalue().splitlines() == [
        "Unmeasured case: no-queues (SAFE)",
        "Unmeasured case: bad-id (NOBADID, the stock driver faults on it)",
        "No unexpected COMM differences"]
    accepted = fixture("COM1", "RDCUCOMM.DRV", "22222222", exports, skip_no_queues=True,
                       results={("inicom", "bad-id"): "0", ("trmcom", "bad-id"): "-1",
                                ("trmcom", "bad-id,retry"): "0"})
    assert {r[:2] for r in accepted if r[1] in ("bad-id", "bad-id,retry")} == {
        ("inicom", "bad-id"), ("cextfcn", "bad-id"), ("cflush", "bad-id"),
        ("trmcom", "bad-id"), ("trmcom", "bad-id,retry")}
    assert compare(bad_stock[1:], accepted[1:], {}, StringIO(), ("3.10", "standard", "COM1")) == 0
    # Only those rows: another RDC difference stays unexpected.
    later = replace(bad_rdc, ("inicom", "baud"), 2, "-5")
    assert compare(bad_stock[1:], later[1:], {}, StringIO(), ("3.10", "standard", "COM1")) == 1
    # The skip belongs to the stock 3.1 standard-mode capture alone.
    for rows_ in (fixture("COM1", "RDCUCOMM.DRV", "22222222", exports, skip_no_queues=True,
                          skip_bad_id=True),
                  fixture("COM1", "COMM.DRV", "11111111", exports, skip_bad_id=True,
                          version="3.00"),
                  fixture("COM1", "COMM.DRV", "11111111", exports, skip_bad_id=True,
                          mode="real")):
        rejected(lambda: validate_capture(rows_))
    rejected(lambda: validate_pair(validate_capture(bad_rdc), validate_capture(bad_stock)))
    rejected(lambda: validate_pair(validate_capture(safe_stock), validate_capture(bad_stock),
                                   allow_same_driver=True))
    bad_index = bad_stock.index(SKIPPED_BAD_ID)
    rejected(lambda: validate_capture(bad_stock[:bad_index] + bad_stock[bad_index + 1:]))
    rejected(lambda: validate_capture(bad_stock[:bad_index] + bad_stock[bad_index + 1:]
                                      + [SKIPPED_BAD_ID]))
    rejected(lambda: read_answers(StringIO("Skipped\tbad-id\tsafe\t-\t-\n")))
    rejected(lambda: read_answers(StringIO("Skipped\tbad-id\tnobadid\t0000\t-\n")))
    # Without the skip the stock answer is compared as before.
    out = StringIO()
    assert compare(safe_stock[1:], replace(safe_rdc, ("inicom", "bad-id"), 2, "-2")[1:], {},
                   out, ("3.10", "standard", "COM1")) == 1
    assert "bad-id (NOBADID" not in out.getvalue()

    # An LPT target's initial DCB moves between stock runs and is not compared;
    # a COM target's is, and so is every later GetCommState of an LPT target.
    moved = "id=128,baud=35333,bits=60,parity=153,stop=4,rls=2367,cts=15516,dsr=1327," \
            "flags=000010011010000,xon=47,xoff=5,xonlim=15544,xofflim=1327,pe=240," \
            "eof=60,evt=62,delay=3882"
    lpt_moved = replace(rdc_rows, LPT_INITIAL, 4, moved)
    out = StringIO()
    assert compare(rdc_rows[1:], lpt_moved[1:], {}, out, ("3.10", "standard", "LPT1")) == 0
    assert out.getvalue().splitlines() == [
        "Unmeasured case: the DCB of GetCommState target,initial (an LPT DCB is"
        " uninitialized until the first SetCommState; its return is compared)",
        "No unexpected COMM differences"]
    assert compare(rdc_rows[1:], lpt_moved[1:], {}, StringIO()) == 1
    com_moved = replace(serial, LPT_INITIAL, 4, moved)
    assert compare(serial[1:], com_moved[1:], {}, StringIO(), ("3.10", "standard", "COM1")) == 1
    closed_moved = replace(rdc_rows, ("GetCommState", "closed-target"), 4, moved)
    assert compare(rdc_rows[1:], closed_moved[1:], {}, StringIO(), ("3.10", "standard", "LPT1")) == 1
    # Only the DCB is exempt: the row's return is compared, alone or with a moved DCB.
    for dcb in (None, moved):
        failed = replace(lpt_moved if dcb else rdc_rows, LPT_INITIAL, 2, "-1")
        out = StringIO()
        assert compare(rdc_rows[1:], failed[1:], {}, out, ("3.10", "standard", "LPT1")) == 1
        assert "+ candidate:" in out.getvalue() and "target,initial\t-1" in out.getvalue()

    # The approved hardware, residue and stock-bug entries, each one exact: an
    # entry changed, removed or added under one of these reasons fails here.
    def rows_of(call, args, before, after, error="-"):
        return ((call, args, str(before), error, "-"),
                (call, args, str(after), "0000" if error != "-" else "-", "-"))

    escape = "EscapeCommFunction"
    groups = {
        "The FTDI adapter cannot run below about 183 baud": [
            rows_of("SetCommState", "target,field={},setup={},value={}".format(field, setup, value),
                    0, -10)
            for field, setup, values in (("BaudRate", "(void)0", (2, 3, 110)),
                                         ("ByteSize", "d.StopBits = 0", (5, 6)),
                                         ("StopBits", "d.ByteSize = 5", (0, 1, 2)))
            for value in values],
        "Stock $EVTGET reads no LPT event word": [
            rows_of("GetCommEventMask", "{},mask={}".format(phase, mask), residue, 0)
            for residue in (119, 117, 207) for phase in ("target", "closed-target")
            for mask in MASKS],
        "AX gives the same error word. Stock DX retains the printer port address.": [
            rows_of(escape, "target,function={}".format(code), 0x3790000 if code == 7 else 0x3780000, 0)
            for code in ESCAPES],
        "Stock Windows 3.0 resets a closed LPT port at I/O base 0": [
            *(rows_of(escape, "closed-target,function={}".format(code), 0x10C00 if code == 7 else 0xC00, 0)
              for code in ESCAPES[7:]),
            *(rows_of("FlushComm", "closed-target,queue={}".format(queue), 0xC00, 0)
              for queue in range(-1, 3)),
            rows_of("SetCommBreak", "closed-target", 0xC00, 0),
            rows_of("ClearCommBreak", "closed-target", 0xC00, 0),
            rows_of("GetCommError", "closed-target,status=null", 0xC00, 0, "0C00")],
        "Stock Windows 3.1 prints on a closed LPT handle": [
            *(rows_of("TransmitCommChar", "closed-target,char={}".format(char), 0, 0x4000)
              for char in (128, 255)),
            *(rows_of("CommWriteString", "closed-target,count={},data=41-repeat".format(count), count, 0)
              for count in IO_COUNTS[1:])],
        "AX gives the same invalid-device error. Stock Windows 3.1 DX retains an unrelated value, 0BFFh.": [
            rows_of(escape, "bad-id={},function={}".format(id_, code), 0xBFF8000, 0x8000)
            for id_ in (127, 131, 255) for code in ESCAPES],
    }
    # Each group applies where the triage found it: the Windows versions, the
    # modes (the $EVTGET residue is the low byte of each one's data segment)
    # and the kind of target port.
    scopes = {
        "The FTDI adapter cannot run below about 183 baud": lambda pair: {
            "ports": {"COM"}, "devices": {"ftdi"}},
        "Stock $EVTGET reads no LPT event word": lambda pair: {
            "versions": {"3.10" if pair[0][2] == "207" else "3.00"},
            "modes": {"real" if pair[0][2] == "119" else "standard"}, "ports": {"LPT"}},
        "AX gives the same error word. Stock DX retains the printer port address.":
            lambda pair: {"versions": {"3.00"}, "ports": {"LPT"}},
        "Stock Windows 3.0 resets a closed LPT port at I/O base 0":
            lambda pair: {"versions": {"3.00"}, "ports": {"LPT"}},
        "Stock Windows 3.1 prints on a closed LPT handle":
            lambda pair: {"versions": {"3.10"}, "ports": {"LPT"}},
        "AX gives the same invalid-device error. Stock Windows 3.1 DX retains an unrelated value, 0BFFh.":
            lambda pair: {"versions": {"3.10"}},
    }
    for prefix, pairs in groups.items():
        listed = {pair for pair, reason in windows30.items() if reason.startswith(prefix)}
        assert listed == set(pairs) and len(pairs) == len(set(pairs)), prefix
        assert len({windows30[pair] for pair in pairs}) == 1, prefix
        for pair in pairs:
            assert windows30.scopes[pair] == scopes[prefix](pair), (prefix, pair)
        before, after = pairs[0]
        out = StringIO()
        scope = windows30.scopes[pairs[0]]
        assert compare([before], [after], windows30, out, within(scope), device_in(scope)) == 0
        assert any(line.startswith("Allowed: " + prefix) for line in out.getvalue().splitlines())
    assert [len(pairs) for pairs in groups.values()] == [8, 30, 14, 14, 5, 42]
    # The other allowances apply everywhere.
    assert set(windows30.scopes) == {pair for pairs in groups.values() for pair in pairs}
    # Every allowance is one exact pair: another candidate result is unexpected. A
    # scoped one applies only within its scope: each other version, mode or port
    # kind it does not name, or an unknown setup, makes its pair unexpected.
    for (before, after), reason in windows30.items():
        scope = windows30.scopes.get((before, after), {})
        left, right = [before] if before else [], [after] if after else []
        device = device_in(scope)
        assert compare(left, right, windows30, StringIO(), within(scope), device) == 0
        if after:
            changed = after[:2] + ("12345",) + after[3:]
            assert compare(left, [changed], windows30, StringIO(), within(scope), device) == 1
        for setup in outside(scope):
            out = StringIO()
            assert compare(left, right, windows30, out, setup, device) == 1, (reason, setup)
            assert "Unexpected difference (its allowance applies to " in out.getvalue()
            assert "Allowed: " not in out.getvalue()
        if scope:
            assert compare(left, right, windows30, StringIO(), None, device) == 1
        # The device decides only where the entry names one.
        for other in ("uart", None):
            assert compare(left, right, windows30, StringIO(), within(scope), other) == int("devices" in scope)
    # The closed-LPT TransmitCommChar exception does not pass on COM1 or on 3.0.
    closed_char = rows_of("TransmitCommChar", "closed-target,char=128", 0, 0x4000)
    for setup, expected in ((("3.10", "standard", "LPT1"), 0), (("3.10", "standard", "COM1"), 1),
                            (("3.00", "standard", "LPT1"), 1), (("3.10", "enhanced", "LPT2"), 0)):
        assert compare([closed_char[0]], [closed_char[1]], windows30, StringIO(), setup) == expected
    # Scope keys are lists of known values; any other key is refused.
    entry = {"baseline": read.rstrip("\n"), "candidate": None, "reason": "fixture removal"}
    for extra in ({"ports": "LPT"}, {"ports": []}, {"ports": ["LPT", "LPT"]}, {"ports": ["PRN"]},
                  {"versions": ["3.1"]}, {"modes": ["386"]}, {"port": ["LPT"]},
                  {"ports": [[]]}, {"ports": [{}]}, {"modes": [3]}, {"devices": ["pl2303"]}):
        rejected(lambda: read_allowances(StringIO(json.dumps([{**entry, **extra}]))))
    scoped = read_allowances(StringIO(json.dumps([{**entry, "versions": ["3.00"], "ports": ["COM"]}])))
    assert scoped.scopes == {(row(entry["baseline"]), None): {"versions": {"3.00"}, "ports": {"COM"}}}

    c_dcb_rows = list(probe_dcb_rows(probe))
    serial_dcb_rows = [fields[:2] for fields in serial if fields[1].startswith("target,field=")]
    assert serial_dcb_rows == c_dcb_rows, "DCB case order differs from rdcucmt.c"
    mutations, remainder = divmod(len(c_dcb_rows), 3)
    assert mutations == 138 and remainder == 0
    print("COMM comparer self-test passed ({} capture checks, {} DCB mutations)".format(
        validation_cases, mutations))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", nargs="?", type=Path)
    parser.add_argument("candidate", nargs="?", type=Path)
    parser.add_argument("--allow", type=Path, default=ALLOW)
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--device", choices=("uart", "ftdi"),
                        help="the device behind RDC's COM port, for the allowances that name one")
    parser.add_argument("--allow-same-driver", action="store_true",
                        help="allow two captures of the same driver binary for a self-check")
    args = parser.parse_args()
    if args.self_test and not (args.baseline or args.candidate):
        self_test()
        return 0
    if not args.baseline or not args.candidate or args.self_test:
        parser.error("give two answer files or --self-test")
    path = args.baseline
    try:
        with path.open(encoding="ascii") as stream:
            baseline = read_answers(stream)
        left = validate_capture(baseline)
        path = args.candidate
        with path.open(encoding="ascii") as stream:
            candidate = read_answers(stream)
        right = validate_capture(candidate)
        validate_pair(left, right, args.allow_same_driver)
        path = args.allow
        with path.open(encoding="ascii") as stream:
            allowed = read_allowances(stream)
    except (OSError, ValueError) as error:
        print("{}: {}".format(path, error), file=sys.stderr)
        return 2
    return compare(baseline[1:], candidate[1:], allowed, sys.stdout, left[0], args.device)


if __name__ == "__main__":
    sys.exit(main())
