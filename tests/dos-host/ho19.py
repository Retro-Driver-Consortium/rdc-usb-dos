"""Checks for the Phase 7 mixed-controller WINSIM reading."""

import re


# (QEMU model, slot, host type). All functions are on bus zero.
CONTROLLERS = (
    ("piix3-usb-uhci", 3, 0),
    ("pci-ohci", 4, 1),
    ("usb-ehci", 5, 2),
    ("qemu-xhci", 6, 3),
)
SWITCHES = {
    "halt": "/WINVXD:31 /NOXHCI /R:2 /SPEED:150",
    "released": "/WINVXD:31 /NOEHCI /R:2 /SPEED:150",
    "candidate": "/WINVXD:31 /WIN /NOOHCI /MULTITT /R:2 /SPEED:150",
    "win-novxd": "/WINVXD:31 /WIN /NOVXD",
}
SWITCHES.update(dict.fromkeys(("media-served", "media-clear"), SWITCHES["released"]))
WIN_ONLY_LEGS = ("candidate", "win-novxd")
WIN_CONFLICT = "RDCUDOS: /WIN and /NOVXD cannot be used together"
PCI_PROBE = "HO19 PROBE PCI"
INPUT_OFF = "HO19 INPUT OFF"
MEDIA_IMAGE = "RDCUENH.386"
MEDIA_REFUSED = "shell: Windows not started: companion image is on a drive served by RDCUDOS"
STOPPED = "shell: Windows starts in 386 enhanced mode: the USB controllers handed over"
HALT = "HO19 simulated EHCI halt proof loss"
RESTARTED = "shell: Windows ended: the USB controllers started afresh"


def devices():
    return ["%s,id=ho%d,bus=pci.0,addr=0x%x" % (model, slot, slot)
            for model, slot, _ in CONTROLLERS]


def records(lines, prefix, widths):
    pattern = re.compile(re.escape(prefix) + "".join(r" ([0-9A-F]{%d})" % n for n in widths))
    rows = []
    for line in lines:
        if line.startswith(prefix + " "):
            match = pattern.fullmatch(line)
            if match is None:
                raise ValueError("malformed " + line)
            rows.append(tuple(int(word, 16) for word in match.groups()))
    return rows


def check_media_served(lines, pci):
    cfg = records(lines, "HO19 CFG", (2,) + (8,) * 9)
    expected = [slot << 3 for _, slot, _ in CONTROLLERS]
    qmp = sorted((d["bus"] << 8) | (d["slot"] << 3) | d["function"]
                 for bus in pci for d in bus["devices"] if d["class_info"]["class"] == 0x0C03)

    def trace(label, cx):
        pattern = re.compile(r"RDCUWIN: 1605h " + label + r" CX=" + cx +
                             r" ES:BX=([0-9A-F]{4}):([0-9A-F]{4})")
        return [(i, match.groups()) for i, line in enumerate(lines)
                if (match := pattern.fullmatch(line))]

    entry = trace("entry", "0000")
    prior = trace("prior", "0000")
    refused = trace("return refused", "0001")
    marks = [line for line in lines if line.startswith("HO19 ") and not line.startswith("HO19 CFG ")]
    refused_in_order = (marks == ["HO19 1605", "HO19 1606"] and lines.count(MEDIA_REFUSED) == 1
                        and lines.index("HO19 1605") < lines.index(MEDIA_REFUSED) < lines.index("HO19 1606"))
    return {
        "all four mixed controllers present": [row[0] for row in cfg] == expected == qmp,
        "1605h refuses the served companion and 1606h returns without an offer":
            refused_in_order,
        "1605h returns the nonzero prior ES:BX unchanged":
            refused_in_order and len(entry) == len(prior) == len(refused) == 1
            and prior[0][1] == refused[0][1] and "0000" not in prior[0][1]
            and lines.index("HO19 1605") < entry[0][0] < prior[0][0] < lines.index(MEDIA_REFUSED)
            < refused[0][0] < lines.index("HO19 1606"),
        "no stop, restart or owed start":
            not any(line in (STOPPED, RESTARTED, HALT)
                    or re.search(r"controllers (?:stopped|started afresh)|start owed|1605h return (?:stopped|SIS)", line)
                    for line in lines),
    }


def pci_functions(pci):
    return [d for bus in pci for d in bus["devices"] if d["class_info"]["class"] == 0x0C03]


def no_stop_or_start(lines):
    return not any(line.startswith(("HO19 APM", "HO19 CFGWRITE")) or
                   re.search(r"stopped in|started afresh|start (?:is )?owed|APM stop|halt proof loss", line)
                   for line in lines)


def check_win_novxd(lines, pci):
    cfg = records(lines, "HO19 CFG", (2,) + (8,) * 9)
    expected_bdfs = [slot << 3 for _, slot, _ in CONTROLLERS]
    qmp = sorted((d["bus"] << 8) | (d["slot"] << 3) | d["function"] for d in pci_functions(pci))
    marks = ["CFG" if line.startswith("HO19 CFG ") else line
             for line in lines if line == WIN_CONFLICT or
             line.startswith(("HO19 ", "RDCUWIN: 1605h ", "RDCUWIN: 1606h "))]
    expected = [WIN_CONFLICT] + ["CFG"] * 4 + ["HO19 1605", "HO19 CHAINED", "HO19 1606", "HO19 RETURN"]
    return {
        "all four mixed controllers present": [row[0] for row in cfg] == expected_bdfs == qmp,
        "the INIT diagnostic precedes the PCI fixture reads, 1605h chains and 1606h returns":
            marks == expected and STOPPED not in lines,
        "no driver PCI probe or writes, APM stop or DOS restart":
            PCI_PROBE not in lines and no_stop_or_start(lines),
    }


def offer_count(shell, contract):
    """The settings rows of the stamped offer. Layout 8 has them in the DOS core's tables,
    so the contract gives their number; layouts 4 and 5 have them in the offer."""
    stamp = contract.to_bytes(4, "little")
    by_layout = {4: 1796, 5: 1804, 8: 168, 9: 168, 10: 168, 12: 168, 13: 168, 14: 168, 16: 168}
    offers = ((int.from_bytes(shell[at + 4:at + 6], "little"),
               int.from_bytes(shell[at + 6:at + 8], "little"))
              for at in (hit.start() for hit in re.finditer(b"RDHO", shell))
              if int.from_bytes(shell[at + 6:at + 8], "little") in by_layout
              and shell[at + 16:at + 20] == stamp)
    (size, version), = offers
    extra = size - by_layout[version]
    # Phase 7's shell offers layout 16, the one WINSIM.COM is built with; an earlier
    # layout belongs to an earlier contract.
    if contract >= 0x2F:
        if version != 16:
            raise ValueError("Invalid DOS offer layout")
        if extra:
            raise ValueError("Invalid DOS offer size")
        return 12                       # rdc-usb-core record 0121
    # From contract 0.45 on the core holds ten settings, so the offer has ten rows.
    if version >= 8 or extra not in (0, 12, 24) or (contract >= 0x2D and extra != 24):
        raise ValueError("Invalid DOS offer size")
    return 8 + extra // 12


def check(log, pci, leg, setting_count):
    """Fail on absent, malformed, duplicate, unexpected or out-of-order evidence."""
    lines = log.splitlines()
    if leg == "win-novxd":
        return check_win_novxd(lines, pci)
    if leg == "media-served":
        return check_media_served(lines, pci)
    if leg == "media-clear":
        checks = check(log, pci, "released", setting_count)
        checks["companion media accepted without a refusal"] = not any(
            line.startswith("shell: Windows not started") for line in lines)
        return checks
    candidate = leg == "candidate"
    halt = leg == "halt"
    excluded = {"candidate": 1, "released": 2, "halt": 3}[leg]
    expected_types = {slot << 3: hc_type for _, slot, hc_type in CONTROLLERS}
    cfg_rows = records(lines, "HO19 CFG", (2,) + (8,) * 9)
    pci_rows = records(lines, "HO19 PCI", (4, 2, 2, 4, 4, 8) + (8,) * 6 + (4, 4))
    counts = records(lines, "HO19 COUNTS", (2,) * 5)
    settings = records(lines, "HO19 SETTINGS", (8, 8, 8, 4, 2, 2, 4, 4))
    entries = records(lines, "HO19 SET", (8,) * 3)
    extra_settings = setting_count - 8
    table_version = {8: 3, 9: 4, 10: 5, 12: 6}[setting_count]
    marks = {STOPPED, RESTARTED, HALT}
    prefixes = ("HO19 CFG ", "HO19 COUNTS ", "HO19 PCI ", "HO19 SETTINGS ", "HO19 SET ")
    observed = [line.split()[1] if line.startswith(prefixes) else line
                for line in lines if line in marks or line.startswith("HO19 ")]
    expected = (["CFG"] * 4 + ["HO19 1605"] + ([HALT] if halt else []) + ["COUNTS"] + ["PCI"] * 4
                + ["SETTINGS"] + ["SET"] * setting_count + [STOPPED, "HO19 PREPARED", "HO19 1606"])
    if candidate:
        expected = [PCI_PROBE, INPUT_OFF] + expected + [INPUT_OFF, "HO19 REVOKED", "HO19 RETURN"]
        sequence = observed == expected
    else:
        expected.append(RESTARTED)
        starts = 3 if leg == "released" else 2
        stop = r"dos: apm: the controllers stopped in \d+ ms; kept %d" % halt
        start = r"dos: apm: the controllers started afresh: %d in \d+ ms" % starts
        stops = [i for i, line in enumerate(lines) if re.fullmatch(stop, line)]
        restarts = [i for i, line in enumerate(lines) if re.fullmatch(start, line)]
        sequence = observed == expected and (
            len(stops) == len(restarts) == 1
            and lines.index("HO19 1605") < stops[0]
            < next(i for i, line in enumerate(lines) if line.startswith("HO19 COUNTS "))
            and lines.index("HO19 1606") < restarts[0]
        )

    # query-pci identifies each real QEMU function. WINSIM reads the raw
    # configuration DWORDs, including bits and unimplemented BARs HMP omits.
    functions = pci_functions(pci)
    qmp = {(d["bus"] << 8) | (d["slot"] << 3) | d["function"]: d for d in functions}
    cfg = {row[0]: row[1:] for row in cfg_rows}
    actual_bdfs = [row[0] for row in pci_rows]
    inventory = (set(qmp) == set(cfg) == set(expected_types)
                 and len(functions) == len(qmp) and len(cfg_rows) == len(cfg)
                 and actual_bdfs == sorted(expected_types))
    dispositions = {"released": (1, 1, 0, 1), "candidate": (3, 0, 3, 3), "halt": (1, 1, 2, 0)}
    expected_rows = []
    if inventory:
        for bdf, hc_type in expected_types.items():
            identity, class_rev, *bars, subsystem = cfg[bdf]
            vendor, device = identity & 0xFFFF, identity >> 16
            desc = qmp[bdf]
            inventory &= (vendor, device) == (desc["id"]["vendor"], desc["id"]["device"])
            inventory &= desc["qdev_id"] == "ho%d" % (bdf >> 3)
            inventory &= class_rev >> 8 == (0x0C0300 | hc_type << 4)
            disposition = dispositions[leg][hc_type]
            expected_rows.append((bdf, hc_type, disposition, vendor, device, class_rev,
                                  *bars, subsystem & 0xFFFF, subsystem >> 16))

    opts = 0x00200000 >> excluded
    # Rows 10 and 11, the xHCI packet alignment and doorbell read-back, are absent at 1.
    values = (5000, 0, 2, int(candidate), 1, 1, 0xFFFFFFFF, 0) + (0, 320, 1, 1)[:extra_settings]
    setting_types = (3, 1, None, None, 3, None, 2, 2) + (3, None, 3, 3)[:extra_settings]
    states = tuple(2 if hc_type == excluded else 0 for hc_type in setting_types)
    lifecycle = ("read-only PCI probe, input off, complete 1605h offer, Prepared and 1606h revocation in order"
                 if candidate else "1605 stop, complete offer, simulated Prepared and 1606 restart in order")
    checks = {
        lifecycle: sequence,
        "offer counts for PCI, reserved units and served BIOS disks": counts == [(4, 2, 0, 1, 0)],
        "all four PCI rows match QMP identity, raw configuration and dispositions":
            inventory and pci_rows == expected_rows,
        "scalar settings match CONFIG.SYS": settings == [(opts, 0, 9 if candidate else 0, 150, 2, 2, table_version, setting_count)],
        "ordered setting IDs, values and states match CONFIG.SYS":
            entries == [(i, value, states[i]) for i, value in enumerate(values)],
    }
    if candidate:
        checks["no PCI writes, APM stop, DOS restart or new input hooks"] = (
            no_stop_or_start(lines) and WIN_CONFLICT not in lines)
    return checks
