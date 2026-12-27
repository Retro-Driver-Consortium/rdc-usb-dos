#!/usr/bin/env python3
"""check-api.py - the programming interface's two headers held to one list.

design record 0007, section 3.6: src/include/rdcuapi.h (C) and
src/include/rdcuapi.inc (NASM) give the interface's names "from one list so that
the two cannot differ". This check is that list's guard, run by both builds: every
name defined as a number in one (`#define NAME value` in the header, `NAME equ
value` in the include file, a name beginning RDCU_) must be defined in the other
with the same value, or the build stops. Values are read as C and NASM write
numbers: decimal, 0x... and ...h hexadecimal. Check the version branch once
with the flag off and once with it on.

    python scripts/check-api.py [--self-test]

Python 3, standard library only.
"""

import os
import re
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, ".."))
C_DEF = re.compile(r"^\s*#define\s+(RDCU_\w+)\s+(\S+)")
ASM_EQU = re.compile(r"^\s*(RDCU_\w+)\s+equ\s+([^;\s]+)", re.IGNORECASE)
C_VERSION_IF = "#if defined(RDCU_API_V09) && !RDCU_API_V09"      # the old version's branch
ASM_VERSION_IF = "%if RDCU_API_OLD"


def number(text):
    t = text.strip()
    if re.fullmatch(r"0[xX][0-9a-fA-F]+", t):
        return int(t, 16)
    if re.fullmatch(r"[0-9][0-9a-fA-F]*[hH]", t):
        return int(t[:-1], 16)
    if re.fullmatch(r"[0-9]+", t):
        return int(t, 10)
    return None


def read(path, pattern, version_if, enabled):
    names = {}
    active = True
    in_version = False
    directive = version_if[0]
    with open(path, "rb") as f:
        text = f.read().decode("ascii")
    for line in text.splitlines():
        if line == version_if:
            in_version = True
            active = not enabled
        elif in_version and line == directive + "else":
            active = enabled
        elif in_version and line == directive + "endif":
            in_version = False
            active = True
        if not active:
            continue
        m = pattern.match(line)
        if not m:
            continue
        v = number(m.group(2))
        if v is None:
            continue                    # a define that is not a number (none so far)
        if m.group(1) in names:
            raise SystemExit("%s: %s defined twice" % (path, m.group(1)))
        names[m.group(1)] = v
    return names


def compare(c, asm):
    errors = []
    for n in sorted(set(c) | set(asm)):
        if n not in asm:
            errors.append("%s is in rdcuapi.h but not in rdcuapi.inc" % n)
        elif n not in c:
            errors.append("%s is in rdcuapi.inc but not in rdcuapi.h" % n)
        elif c[n] != asm[n]:
            errors.append("%s is %d in rdcuapi.h but %d in rdcuapi.inc" % (n, c[n], asm[n]))
    return errors


def check_generic(names, version):
    expected = {"RDCU_API_MAJOR": 0, "RDCU_API_MINOR": version,
                "RDCU_API_VERSION": version, "RDCU_API_VERSION_09": 9,
                "RDCU_USB_RESERVED_FIRST": 0xAA, "RDCU_USB_RESERVED_LAST": 0xAF,
                "RDCU_USB_HANDLE_BIT": 0x80000000, "RDCU_USB_OPEN_FLAGS_MASK": 0xFFFF,
                "RDCU_USB_OPEN_LEASE_SHIFT": 16, "RDCU_USB_LEASE_DEFAULT": 60,
                "RDCU_USB_LEASE_MIN": 60, "RDCU_USB_LEASE_MAX": 600}
    functions = "OPEN CLOSE CONTROL IDENT XFER RESETEP BENCH READQ POLL CANCEL".split()
    statuses = "BADARG PENDING USBSTALL XFERTIMEOUT XFERCANCEL UNSUPPORTED".split()
    expected.update(("RDCU_FN_USB_" + n, i) for i, n in enumerate(functions, 0xA0))
    expected.update(("RDCU_E_" + n, i) for i, n in enumerate(statuses, 9))
    layouts = (
        ("USBIDENT", "GENERATION MAX_TRANSFER MAX_CONTROL FLAGS VID PID", (0, 4, 8, 10, 12, 14)),
        ("USBBENCH", "BYTES_PER_TRANSFER COUNT TIMEOUT_MS DEPTH RESERVED", (0, 4, 8, 12, 14)),
        ("USBBENCH_RESULT", "BYTES_MOVED ELAPSED_MS COMPLETED PEAK_ACTIVE STATUS", (0, 4, 8, 12, 14)),
    )
    for prefix, fields, offsets in layouts:
        expected["RDCU_" + prefix + "_BYTES"] = 16
        expected.update(("RDCU_" + prefix + "_" + n, i) for n, i in zip(fields.split(), offsets))
    expected.update(RDCU_API_VERSION_10=10, RDCU_FN_SER_PORTS=0x80, RDCU_FN_SER_RATE=0x81,
                    RDCU_SER_RESERVED_KICK=0x82, RDCU_SERPORT_BYTES=32)
    fields = "INDEX COM STATE KIND ID VID PID RESERVED RATE SEGMENT OFFSET NAME".split()
    expected.update(("RDCU_SERPORT_" + n, i) for n, i in
                    zip(fields, (0, 1, 2, 3, 4, 6, 8, 10, 12, 16, 18, 20)))
    kinds = "UNKNOWN ACM FTDI PL2303 CP210X CH34X".split()
    expected.update(("RDCU_SER_KIND_" + n, i) for i, n in enumerate(kinds))
    expected.update(RDCU_SER_STATE_PRESENT=1, RDCU_SER_STATE_OPEN=2, RDCU_SER_STATE_FOSSIL=4)
    pointer = {
        "RDCU_API_VERSION_11": 11, "RDCU_FN_PTR_REGISTER": 0x90,
        "RDCU_FN_PTR_WITHDRAW": 0x91, "RDCU_FN_PTR_MAILBOX": 0x92,
    }
    pointer.update(("RDCU_PTR_" + n, v) for n, v in {
        "MARKER": 0x5054, "ID_NONE": 0, "ID_USB": 1, "ID_WINHID": 2, "ID_BIOS": 3,
        "F_AUX": 1, "F_ROUTE": 2, "F_DISJOINT": 4, "F_KNOWN": 7,
        "PROTO": 1, "NAME_BYTES": 16, "REPORT_BYTES": 16,
        "REPORT_F_ABS": 1, "REPORT_F_OVERRUN": 2,
        "LEASE_TICKS": 36, "RENEW_TICKS": 9, "CLAIM_TICKS": 9, "TICK_WRAP": 0x1800B0,
        "CALL_BYTES": 52,
    }.items())
    fields = "DX DY ABSX ABSY WHEEL BUTTONS ID FLAGS SEQ".split()
    pointer.update(("RDCU_PTR_REPORT_" + n, v)
                   for n, v in zip(fields, (0, 2, 4, 6, 8, 9, 10, 11, 12)))
    pointer.update(("RDCU_PTR_BTN_" + n, 1 << i)
                   for i, n in enumerate("LEFT RIGHT MIDDLE BACK FORWARD".split()))
    pointer.update(("RDCU_PTR_OP_" + n, i)
                   for i, n in enumerate("PUT RENEW READ CLOSE START ACKDIS".split()))
    serial = {
        "RDCU_API_VERSION_12": 12,
        "RDCU_FN_SER_XFER": 131,
        "RDCU_AL_SER_STAGE": 4,
    }
    fields = ("TOKEN BAUD DATA_BITS PARITY STOP_CODE PARITY_CHECK SETTINGS_COUNT FLOW "
              "XON XOFF XON_LIM XOFF_LIM ROOT_PSP TX_OFF TX_SEG TX_COUNT RX_OFF RX_SEG "
              "RX_ROOM ACK_OVERRUN ACK_PARITY ACK_FRAMING ACK_BREAK FLAGS "
              "USER_RX_CAPACITY USER_RX_FREE ACK_CTS ACK_DSR ACK_RI_END ACK_DCD MANUAL "
              "INPUT_RSV OUT_TOKEN PRESENT GENERATION LIFECYCLE MODEM LINE_EVENTS "
              "MODEM_DELTAS OVERRUN PARITY_EVENT FRAMING BREAK_EVENT CTS DSR RI_END DCD "
              "TX_TAKEN RX_RETURNED TX_CORE TX_INFLIGHT TX_RING WORK FLOW_STATE GATES "
              "OUT_RSV SETTINGS_PUBLISHED SETTINGS_APPLIED TX_PURGE_PUBLISHED "
              "RX_PURGE_PUBLISHED TX_PURGE_APPLIED RX_PURGE_APPLIED TAIL_RSV BYTES SLOTS").split()
    offsets = (0, 4, 8, 9, 10, 11, 12, 14, 16, 17, 18, 20, 22, 24, 26, 28, 30, 32, 34,
               36, 37, 38, 39, 40, 42, 44, 46, 47, 48, 49, 50, 51, 52, 56, 57, 58, 59,
               60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 72, 74, 76, 78, 80, 81, 82,
               83, 84, 86, 88, 89, 90, 91, 92, 96, 4,)
    serial.update(("RDCU_SERXFER_" + n, v) for n, v in zip(fields, offsets))
    fields = ("TRANSFER TAKE RELEASE STATUS LEASE").split()
    offsets = (0, 1, 2, 3, 4,)
    serial.update(("RDCU_SERXFER_OP_" + n, v) for n, v in zip(fields, offsets))
    fields = ("HOLD RENEW").split()
    offsets = (0, 1,)
    serial.update(("RDCU_SERXFER_LEASE_" + n, v) for n, v in zip(fields, offsets))
    fields = ("RING_ONLY SETTINGS PURGE_TX PURGE_RX DTR RTS BREAK RETAKE REPLAY KNOWN").split()
    offsets = (1, 2, 4, 8, 16, 32, 64, 128, 256, 511,)
    serial.update(("RDCU_SERXFER_F_" + n, v) for n, v in zip(fields, offsets))
    fields = ("NONE SETXOFF SETXON SETRTS CLRRTS SETDTR CLRDTR").split()
    offsets = (0, 1, 2, 3, 4, 5, 6,)
    serial.update(("RDCU_SERXFER_MANUAL_" + n, v) for n, v in zip(fields, offsets))
    fields = ("AWAY ABSENT PRESENT").split()
    offsets = (0, 1, 2,)
    serial.update(("RDCU_SERXFER_LIFE_" + n, v) for n, v in zip(fields, offsets))
    fields = ("RAN OWED STAGED READY MISMATCH").split()
    offsets = (1, 2, 4, 8, 32,)
    serial.update(("RDCU_SERXFER_WORK_" + n, v) for n, v in zip(fields, offsets))
    fields = ("REMOTE_HOLD XOFF_SENT TX_HALTED BRIDGE_IDLE MANUAL_HOLD").split()
    offsets = (1, 2, 4, 8, 16,)
    serial.update(("RDCU_SERXFER_FLOW_" + n, v) for n, v in zip(fields, offsets))
    fields = ("TX_PURGED RX_PURGED INITIAL_RELEASED SETTINGS_FAILED").split()
    offsets = (1, 2, 4, 8,)
    serial.update(("RDCU_SERXFER_GATE_" + n, v) for n, v in zip(fields, offsets))
    fields = ("OVERRUN PARITY FRAMING BREAK ATTRIBUTED").split()
    offsets = (1, 2, 4, 8, 128,)
    serial.update(("RDCU_SERXFER_LINE_" + n, v) for n, v in zip(fields, offsets))
    fields = ("CTS DSR RI_END DCD").split()
    offsets = (1, 2, 4, 8,)
    serial.update(("RDCU_SERXFER_MODEM_" + n, v) for n, v in zip(fields, offsets))
    fields = ("REQ RESULT TX RX END BYTES").split()
    offsets = (0, 32, 160, 1184, 3232, 4096,)
    serial.update(("RDCU_SERXFER_STAGE_" + n, v) for n, v in zip(fields, offsets))
    expected.update(serial)
    expected.update(pointer)
    errors = ["%s must be %d for records 0045, 0047, 0049 and 0016" % (n, v)
              for n, v in expected.items() if names.get(n) != v]
    errors.extend("%s uses a reserved function number" % n for n, v in names.items()
                  if n.startswith("RDCU_FN_") and
                  ((v == 0x82 or 0x84 <= v <= 0x8F) or 0x93 <= v <= 0x9F or 0xAA <= v <= 0xAF))
    functions = [v for n, v in names.items() if n.startswith("RDCU_FN_")]
    if len(set(functions)) != len(functions):
        errors.append("duplicate function number")
    return errors


def self_test():
    ok = True
    cases = [
        ({"RDCU_A": 1, "RDCU_B": 0x23}, {"RDCU_A": 1, "RDCU_B": 0x23}, 0),
        ({"RDCU_A": 1}, {"RDCU_A": 2}, 1),
        ({"RDCU_A": 1, "RDCU_B": 2}, {"RDCU_A": 1}, 1),
        ({"RDCU_A": 1}, {"RDCU_A": 1, "RDCU_C": 3}, 1),
    ]
    for i, (c, a, want) in enumerate(cases):
        got = len(compare(c, a))
        if got != want:
            print("check-api self-test case %d: %d errors, expected %d" % (i, got, want))
            ok = False
    for text, want in (("0x23", 0x23), ("23h", 0x23), ("0C0h", 0xC0), ("35", 35), ("'RD'", None)):
        if number(text) != want:
            print("check-api self-test: %r read as %r" % (text, number(text)))
            ok = False
    with tempfile.TemporaryDirectory() as work:
        h = os.path.join(work, "rdcuapi.h")
        inc = os.path.join(work, "rdcuapi.inc")
        with open(h, "w", encoding="ascii", newline="\r\n") as f:
            f.write(f"{C_VERSION_IF}\n#define RDCU_API_MINOR 8\n"
                    "#else\n#define RDCU_API_MINOR 9\n#endif\n#define RDCU_NEW 1\n")
        with open(inc, "w", encoding="ascii", newline="\r\n") as f:
            f.write(f"{ASM_VERSION_IF}\nRDCU_API_MINOR equ 8\n"
                    "%else\nRDCU_API_MINOR equ 9\nRDCU_NEW equ 1\n%endif\n")
        for enabled, want in ((0, ["RDCU_NEW is in rdcuapi.h but not in rdcuapi.inc"]), (1, [])):
            c = read(h, C_DEF, C_VERSION_IF, enabled)
            asm = read(inc, ASM_EQU, ASM_VERSION_IF, enabled)
            got = compare(c, asm)
            if got != want:
                print("check-api self-test flag %d: %r, expected %r" % (enabled, got, want))
                ok = False
    print("check-api self-test: %s" % ("passed" if ok else "FAILED"))
    return ok


def main(argv):
    if "--self-test" in argv:
        return 0 if self_test() else 1
    h = os.path.join(REPO, "src", "include", "rdcuapi.h")
    inc = os.path.join(REPO, "src", "include", "rdcuapi.inc")
    failed = False
    for enabled in (0, 1):
        c = read(h, C_DEF, C_VERSION_IF, enabled)
        asm = read(inc, ASM_EQU, ASM_VERSION_IF, enabled)
        errors = compare(c, asm) + check_generic(c, 13 if enabled else 8)
        for e in errors:
            print("check-api: " + e)
        print("check-api: flag %d, %d names, %d differences" % (enabled, len(c), len(errors)))
        failed |= bool(errors)
    return int(failed)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
