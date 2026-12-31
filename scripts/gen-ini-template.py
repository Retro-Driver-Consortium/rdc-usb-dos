#!/usr/bin/env python3
"""Generate src/dos/rdcusbd.ini beside rdcusb-keys.txt and the key references.

Run with python -I. --test writes only out/dos/test/RDCUSBD.INI.
--core DIR selects the core checkout or an extracted test source tree.
"""

import argparse
from collections import namedtuple
import os
from pathlib import Path
import re
import subprocess
import sys
import textwrap

ROOT = Path(__file__).resolve().parent.parent
KEYS = "src/dos/rdcusb-keys.txt"
TEMPLATE = "src/dos/rdcusbd.ini"
TEST_TEMPLATE = "out/dos/test/RDCUSBD.INI"
SETTINGS_DOC = "docs/using/dos-settings-file.md"
SWITCH_DOC = "docs/using/dos-driver-switches.md"
CORE_HEADER = "src/include/rdcuhost.h"
XHCI_HEADER = "src/xhci/xhci_hw.h"
NO_KEY = {"/NOINI"}
KINDS = ("flag", "number", "enum", "list")
Row = namedtuple("Row", "name kind low high default switches spelling contract group flags owner explanation")


def source_dir(project, variable, probe, override=None):
    if override or os.environ.get(variable):
        return Path(override or os.environ[variable])
    local = ROOT / "tools" / project
    return local if (local / probe).is_file() else ROOT.parent / project


def pinned_source(tree, pin_name, paths):
    pin_file = ROOT / "src/dos" / (pin_name + ".commit")
    pin, = (line.strip() for line in pin_file.read_text(encoding="ascii").splitlines()
            if line.strip() and not line.startswith("#"))
    if not re.fullmatch(r"[0-9a-f]{40}", pin):
        raise ValueError("invalid pin in " + str(pin_file))
    sources = {}
    for path in paths:
        if (tree / ".git").exists():
            command = ["git", "--no-optional-locks", "-C", str(tree),
                       "-c", "protocol.allow=never", "show", pin + ":" + path]
            data = subprocess.check_output(command, timeout=30)
        else:
            data = (tree / path).read_bytes()
        sources[path] = data.decode("ascii").replace("\r\n", "\n")
    return sources


def read_core(override):
    tree = source_dir("rdc-usb-core", "RDCU_CORE", CORE_HEADER, override)
    core = pinned_source(tree, "core", (CORE_HEADER,))
    values = defines(core[CORE_HEADER])
    timeout = "RDCU_SET_XHCI_COMMAND_TIMEOUT"
    if timeout + "_MS" in values and not any(
            name + "_MIN" in values for name in (timeout, timeout + "_MS")):
        core.update(pinned_source(tree, "core", (XHCI_HEADER,)))
    return core


def defines(source):
    matches = re.findall(r"^#define[ \t]+(\w+)[ \t]+(0x[0-9a-f]+|[0-9]+)[ul]*"
                         r"[ \t]*(?:/\*[^\n]*\*/[ \t]*)?$", source, re.M | re.I)
    return {name: int(value, 16 if value.lower().startswith("0x") else 10)
            for name, value in matches}


def contract_values(core):
    header = core[CORE_HEADER]
    values = defines(header)
    count = values["RDCU_SET_COUNT"]
    metadata = {"RDCU_SET_ABSENT", "RDCU_SET_FOUND", "RDCU_SET_INVALID",
                "RDCU_SET_COUNT", "RDCU_SET_TABLE_VERSION"}
    declared = set(re.findall(r"^#define[ \t]+(RDCU_SET_\w+)", header, re.M))
    ids = {name: values[name] for name in declared - metadata
           if not name.endswith(("_DEFAULT", "_MIN", "_MAX"))}
    if sorted(ids.values()) != list(range(count)):
        raise ValueError("core setting identifiers do not cover RDCU_SET_COUNT exactly")
    return ids, values


def contract_range(core, values, identifier, stem):
    for name in dict.fromkeys((identifier, stem)):
        if name + "_MIN" in values or name + "_MAX" in values:
            return values[name + "_MIN"], values[name + "_MAX"]
    # This contract header supplies defaults. The timeout has its own
    # core bounds. The other limits describe the DOS host's accepted
    # values, including the DOS log scale and the on/off settings.
    if identifier == "RDCU_SET_XHCI_COMMAND_TIMEOUT_MS":
        xhci = defines(core[XHCI_HEADER])
        return xhci["XHCI_COMMAND_TIMEOUT_MIN_MS"], xhci["XHCI_COMMAND_TIMEOUT_MAX_MS"]
    return {
        "RDCU_SET_DEBUG_LEVEL": (0, 4),
        "RDCU_SET_HUB_MULTI_TT": (0, 1),
        "RDCU_SET_USB3_HUBS": (0, 1),
        "RDCU_SET_ISO_BEFORE_INTERRUPT": (0, 1),
        "RDCU_SET_VENDOR_CONFIG": (0, 1),
        "RDCU_SET_OHCI_OUT_PACKETS": (0, 0xffffffff),
        "RDCU_SET_ISO_QUEUE_MS": (0, 0xffffffff),
        # The core judges these: 0, 1 and 2 have meanings, and it reads a
        # value above 2 as 1 and logs it (core record 0121, section 8).
        "RDCU_SET_XHCI_PACKET_ALIGN": (0, 0xffffffff),
        "RDCU_SET_XHCI_DOORBELL_READBACK": (0, 0xffffffff),
    }[identifier]


def parse_rows(table, core):
    ids, values = contract_values(core)
    rows = []
    names = set()
    covered = set()
    for line in table.splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        cells = [cell.strip() for cell in line.split("|")]
        if len(cells) != len(Row._fields):
            raise ValueError("wrong number of columns: " + line)
        row = Row(*cells)
        if not re.fullmatch(r"RdcUsb[A-Za-z0-9]{1,34}", row.name) or row.name.lower() in names:
            raise ValueError("invalid or duplicate key " + row.name)
        names.add(row.name.lower())
        flags = set() if row.flags == "-" else set(row.flags.split(","))
        if flags - {"answered", "test", "pending", "clamp", "bits", "explicit"}:
            raise ValueError("unknown flags for " + row.name)
        if row.owner not in (("host",) if "answered" in flags else ("1", "2")):
            raise ValueError("invalid effect owner for " + row.name)
        if row.contract != "-":
            if (row.low, row.high) != ("-", "-") or (
                    "answered" in flags and row.default != "-"):
                raise ValueError("contract values repeated for " + row.name)
            if row.contract not in ids:
                if "pending" in flags:
                    continue
                raise ValueError("unknown contract id " + row.contract)
            if row.contract in covered:
                raise ValueError("duplicate contract id " + row.contract)
            covered.add(row.contract)
            if "answered" not in flags:
                stem = row.contract
                if stem + "_DEFAULT" not in values and stem.endswith("_MS"):
                    stem = stem[:-3]
                lo, hi = contract_range(core, values, row.contract, stem)
                default = values[stem + "_DEFAULT"] if row.default == "-" else row.default
                row = row._replace(low=lo, high=hi, default=default)
        if "answered" in flags:
            if row.kind != "-" or row.switches != "-" or row.spelling != "-":
                raise ValueError("answered-only name accepts a value: " + row.name)
        else:
            if row.kind not in KINDS:
                raise ValueError("unknown key kind for " + row.name)
            if row.switches != "-" and not all(
                    re.fullmatch(r"/[A-Z0-9]+(?::(?:n|list|[A-Z0-9]+))?", switch)
                    for switch in row.switches.split(",")):
                raise ValueError("invalid switch list for " + row.name)
            if not re.fullmatch(r"[-A-Za-z0-9/:{},=]+", row.spelling):
                raise ValueError("invalid switch recipe for " + row.name)
            lo, hi = int(row.low), int(row.high)
            default = row.default if row.kind == "list" else int(row.default)
            if not 0 <= lo <= hi <= 0xffffffff or (
                    row.kind != "list" and not lo <= default <= hi):
                raise ValueError("invalid bounds or default for " + row.name)
            row = row._replace(low=lo, high=hi, default=default)
            if row.kind == "enum":
                choices = [int(item.split("=")[0]) for item in row.spelling.split(",")]
                if len(set(choices)) != len(choices) or default not in choices or min(choices) != lo or max(choices) != hi:
                    raise ValueError("invalid choices for " + row.name)
        rows.append(row._replace(flags=flags))
    if ids.keys() - covered:
        raise ValueError("missing contract rows: " + ", ".join(sorted(ids.keys() - covered)))
    return rows


def crlf(text):
    lines = text.replace("\r\n", "\n").split("\n")
    return "\r\n".join(lines).encode("ascii")


def accepted(rows):
    return [row for row in rows if "answered" not in row.flags]


def limits(row):
    if row.kind == "enum":
        return ", ".join(item.split("=")[0] for item in row.spelling.split(","))
    if row.kind == "list":
        return "%s to %s characters with a list" % (row.low, row.high)
    return "%s to %s" % (row.low, row.high)


def default_text(row):
    return "(empty)" if row.default == "" else str(row.default)


def template(rows, test=False):
    lines = ["[RdcUsb]", ""]
    included = [row for row in accepted(rows) if test or "test" not in row.flags]
    for row in included:
        # An approved text is kept word for word: one too long for a line goes on.
        comment = "; " + row.explanation
        lines.extend([comment] if len(comment) <= 255 else textwrap.wrap(
            row.explanation, 250, initial_indent="; ", subsequent_indent="; ",
            break_long_words=False, break_on_hyphens=False))
        lines.append("; Range: %s. Default: %s." % (limits(row), default_text(row)))
        if row.switches != "-":
            switches = [s for s in row.switches.split(",") if s != "/WINVXD:n"]
            note = ("; Same as the switch " if len(switches) == 1 else "; Same as the switches ")
            # A value switch with no text form (no INIT effect) is still the same as its key.
            if row.spelling == "-" and not any(":" in item for item in switches):
                note = "; Level 3 is the same as the switch "
            if row.name == "RdcUsbUseInterrupts":   # each switch is one of the values
                lines.append("; Same as the switches /IRQ (1) and /POLL (0).")
            else:
                lines.append(note + ", ".join(switches) + ".")
        lines.extend([";%s=%s" % (row.name, row.default), ""])
    data = crlf("\n".join(lines))
    if len(data) >= 32768:
        raise ValueError("RDCUSBD.INI must be under 32 KB")
    if any(len(line) > 255 for line in lines):
        raise ValueError("RDCUSBD.INI contains a line over 255 characters")
    return data


def symbol(row):
    return "RDCU_INI_" + row.name[6:].upper()


def constants(rows):
    keys = accepted(rows)
    yield "RDCU_INI_KEY_COUNT", len(keys)
    yield "RDCU_INI_ANSWERED_COUNT", len(rows) - len(keys)
    yield "RDCU_INI_NO_CONTRACT", 65535
    yield "RDCU_INI_TEST", 1
    yield "RDCU_INI_CLAMP", 2
    yield "RDCU_INI_BITS", 4
    for index, kind in enumerate(KINDS):
        yield "RDCU_INI_KIND_" + kind.upper(), index
    for index, row in enumerate(keys):
        name = symbol(row)
        yield name + "_ID", index
        yield name + "_PASS", int(row.owner)
        yield name + "_MIN", row.low
        yield name + "_MAX", row.high
        if row.kind != "list":
            yield name + "_DEFAULT", row.default


def recipe_budget(row):
    if row.spelling == "-":
        return 0
    if row.kind == "enum" or "bits" in row.flags:
        choices = [text for _, text in (item.split("=") for item in row.spelling.split(","))]
        sizes = [len(text) + 1 for text in choices if text]
        return sum(sizes) if "bits" in row.flags else max(sizes, default=0)
    return 1 + len(row.spelling.replace("{n}", str(row.high))
                  .replace("{list}", " " * (row.high if row.kind == "list" else 0)))


def asm_table(rows):
    lines = ["; Generated from rdcusb-keys.txt by gen-ini-template.py.",
             "%ifndef RDCUIKEY_INC", "%define RDCUIKEY_INC", ""]
    lines.extend("%s equ %s" % item for item in constants(rows))
    keys = accepted(rows)
    if len(keys) >= 255:
        raise ValueError("INI key index exceeds the result block field")
    lines.append("RDCU_INI_TEXT_SIZE equ %d" % (1 + sum(map(recipe_budget, keys))))
    options = [(row, switch[1:]) for row in keys for switch in row.switches.split(",")
               if re.fullmatch(r"/[A-Z0-9]+", switch)]
    for switch in sorted({name for _, name in options} | {name[1:] for name in NO_KEY}):
        lines.append(f"%define RDCU_INI_OPTION_{switch}")
    lines.append("%macro rdcu_ini_emit_tables 0")
    lines.append("rdcu_ini_keys:")
    for row in keys:
        if row.owner != "1" or row.spelling == "-":
            continue
        name = symbol(row)
        label = name.lower()
        flags = (2 if "clamp" in row.flags else 0) | (4 if "bits" in row.flags else 0)
        lines.extend([
            "    dw %s_name, %s_recipe, %s_ID" % (label, label, name),
            "    db RDCU_INI_KIND_%s, %s" % (row.kind.upper(), flags),
            "    dd %s_MIN, %s_MAX" % (name, name),
            "    dw %s" % (label + "_list" if row.kind == "list" else "0"),
        ])
    lines.append("rdcu_ini_keys_end:")
    for row in keys:
        if row.owner != "1" or row.spelling == "-":
            continue
        label = symbol(row).lower()
        # ini_parse_line matches the RdcUsb prefix once, from the section's name.
        lines.extend(['%s_name: db "%s", 0' % (label, row.name[6:]),
                      '%s_recipe: db "%s", 0' % (label, row.spelling)])
    # apart from the tables: both passes read it, so it stays in the settings workspace
    lines.extend(["%endmacro", "", "%macro rdcu_ini_option_names 0"])
    lines.append("ini_option_names:")
    for row, switch in options:
        lines.append('    db %s_ID, %s_PASS, "%s", 0' %
                     (symbol(row), symbol(row), switch))
    lines.extend(["    db 255", "%endmacro", "", "%macro rdcu_ini_list_buffers 0"])
    for row in keys:
        if row.owner == "1" and row.kind == "list":
            lines.append("%s_list: times %s_MAX + 1 db 0" %
                         (symbol(row).lower(), symbol(row)))
    lines.extend(["%endmacro", "", "%endif", ""])
    return "\n".join(lines)


def c_header(rows):
    lines = ["/* Generated from rdcusb-keys.txt by gen-ini-template.py. */",
             "#ifndef RDCUIKEY_H", "#define RDCUIKEY_H", ""]
    lines.extend("#define %s %sUL" % item for item in constants(rows))
    lines.extend(["", "/* Define X(name, key_id, contract_id) to emit each map entry. */",
                  "#define RDCU_INI_NAME_MAP(X)"])
    lines.extend('    X("%s", %s_ID, %s)' %
                 (row.name, symbol(row),
                  row.contract if row.contract != "-" else "RDCU_INI_NO_CONTRACT")
                 for row in accepted(rows))
    start = lines.index("#define RDCU_INI_NAME_MAP(X)")
    lines[start:-1] = [line + " " + chr(92) for line in lines[start:-1]]
    lines.extend(["", "/* Bounds, defaults and command-line spellings. */",
                  "#define RDCU_INI_DETAILS(X)"])
    start = len(lines) - 1
    for row in accepted(rows):
        name = symbol(row)
        switches = "" if row.switches == "-" else row.switches
        switches = switches.replace(":list", "").replace(":n", "").replace(",", " ")
        flags = "RDCU_INI_TEST" if "test" in row.flags else "0"
        default = "0" if row.kind == "list" else name + "_DEFAULT"
        lines.append('    X(%s_MIN, %s_MAX, %s, "%s", %s, RDCU_INI_KIND_%s)' %
                     (name, name, default, switches, flags, row.kind.upper()))
    lines[start:-1] = [line + " " + chr(92) for line in lines[start:-1]]
    lines.extend(["", "/* Assigned defaults that must remain active in Setup. */",
                  "#define RDCU_INI_EXPLICIT_DEFAULTS(X)"])
    explicit = ['    X("%s")' % row.name for row in accepted(rows)
                if "explicit" in row.flags]
    if explicit:
        lines[-1:] = [line + " " + chr(92) for line in lines[-1:] + explicit[:-1]] + explicit[-1:]
    lines.extend(["", "#define RDCU_INI_PARSE_TABLE(X)"])
    start = len(lines) - 1
    for row in accepted(rows):
        options = (2 if "clamp" in row.flags else 0) | (4 if "bits" in row.flags else 0)
        if "test" in row.flags:
            options |= 1
        lines.append('    X("%s", %s, %d, "%s")' %
                     (row.name, symbol(row) + "_PASS", options,
                      "" if row.spelling == "-" else row.spelling))
    lines[start:-1] = [line + " " + chr(92) for line in lines[start:-1]]
    lines.extend(["", "#define RDCU_INI_ANSWERED_NAMES(X)"])
    start = len(lines) - 1
    lines.extend('    X("%s")' % row.name for row in rows if row.owner == "host")
    lines[start:-1] = [line + " " + chr(92) for line in lines[start:-1]]
    lines.extend(["", "#endif", ""])
    return "\n".join(lines)


def marked_section(doc, body):
    begin = "<!-- BEGIN GENERATED KEYS -->\n"
    end = "<!-- END GENERATED KEYS -->"
    if doc.count(begin) != 1 or doc.count(end) != 1:
        raise ValueError("expected one pair of generated key markers")
    head, tail = doc.split(begin)
    _, foot = tail.split(end)
    return head + begin + body + end + foot


# the sentence that follows a group's table in the settings page
GROUP_NOTES = {
    "Storage": "In Windows 3.x 386 enhanced mode a UAS drive is used with UAS as in DOS, with the same "
               "`RdcUsbUas` settings; a disk DOS served over Bulk-Only stays on it there.",
}


def settings_doc(rows, doc):
    lines = [""]
    for group in dict.fromkeys(row.group for row in accepted(rows)):
        lines.extend(["### " + group, "",
                      "| Key | Default | Range | Switch | What it does |",
                      "|---|---|---|---|---|"])
        for row in accepted(rows):
            if row.group == group:
                switches = ", ".join("`%s`" % s for s in row.switches.split(",")
                                     if s != "/WINVXD:n") if row.switches != "-" else "-"
                lines.append("| `%s` | %s | %s | %s | %s |" %
                             (row.name, default_text(row), limits(row), switches, row.explanation))
        lines.append("")
        if group in GROUP_NOTES:
            lines.extend([GROUP_NOTES[group], ""])
    lines.extend(["The test keys appear in the template for test builds.", "",
                  "The driver supplies these values itself and ignores them in the file.", ""])
    lines.extend("- `%s`. %s" % (row.name, row.explanation)
                 for row in rows if "answered" in row.flags)
    lines.append("")
    return marked_section(doc, "\n".join(lines) + "\n")


def switch_doc(rows, doc):
    by_switch = {switch.split(":")[0]: row.name for row in accepted(rows)
                 for switch in row.switches.split(",") if switch != "-"}
    lines = []
    for line in doc.split("\n"):
        if line.startswith("| Switch | What it does |"):
            line = "| Switch | What it does | INI key |"
        elif line in ("|---|---|", "|---|---|---|") and lines[-1] == "| Switch | What it does | INI key |":
            line = "|---|---|---|"
        else:
            match = re.match(r"^\| `(/\w+)(?::[^\x60]+)?` \|([^|]*)\|", line)
            if match:
                switch = match[1]
                if switch not in by_switch and switch not in NO_KEY:
                    raise ValueError("documented switch has no key: " + switch)
                key = "`%s`" % by_switch[switch] if switch in by_switch else "-"
                line = "%s %s |" % (match[0], key)
        lines.append(line)
    return "\n".join(lines)


def outputs(rows, core, docs):
    return {
        TEMPLATE: template(rows),
        "src/dos/rdcuikey.inc": crlf(asm_table(rows)),
        "src/dos/rdcuikey.h": crlf(c_header(rows)),
        SETTINGS_DOC: crlf(settings_doc(rows, docs[SETTINGS_DOC])),
        SWITCH_DOC: crlf(switch_doc(rows, docs[SWITCH_DOC])),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--core", metavar="DIR")
    parser.add_argument("--test", action="store_true")
    args = parser.parse_args()
    try:
        core = read_core(args.core)
        rows = parse_rows((ROOT / KEYS).read_text(encoding="ascii"), core)
        if args.test:
            files = {TEST_TEMPLATE: template(rows, test=True)}
        else:
            docs = {path: (ROOT / path).read_text(encoding="ascii")
                    for path in (SETTINGS_DOC, SWITCH_DOC)}
            files = outputs(rows, core, docs)
        for path, data in files.items():
            (ROOT / path).parent.mkdir(parents=True, exist_ok=True)
            (ROOT / path).write_bytes(data)
            print(path)
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
        print("INI generator: %s" % error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
