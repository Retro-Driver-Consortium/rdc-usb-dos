#!/usr/bin/env python3
"""The Windows 16-bit drivers put the interrupt flag back by STI, not by POPF.

In protected mode POPF does not set it there (the drivers run at the applications'
privilege level), so a CLI closed by POPF leaves Windows without interrupts. In the
drivers' folders "popf" is allowed only in the two real mode call helpers below, which
close no CLI; assembly uses popf_if (src/include/rdcupopf.inc)."""
import argparse
import re
from pathlib import Path

FOLDERS = ("src/sound", "src/mouse", "src/comm")
MACRO = "src/include/rdcupopf.inc"
MACRO_BODY = "test byte [bp+3], 2"
POPF = re.compile(r"\bpopf[dw]?\b", re.IGNORECASE)
# (file, pragma): POPF that restores the flags around an INT, closing no CLI
ALLOWED = (("src/comm/rdcucomm.c", "printer_int17"), ("src/comm/rdcucomm.c", "usb_int2f"))
RESTORES = (("src/sound/rdcusnd.c", "static void irqrestore(WORD f)\n{\n    if (f & 0x200) sti();\n}"),
            ("src/sound/rdcubeep.c", "static void irqrestore(WORD f)\n{\n    if (f & 0x200) sti();\n}"),
            ("src/comm/rdcucomm.c", "    if (flags & 0x200)\n        com_on();\n    else\n        com_off();\n"))


def code(name, text):
    """The text without comments; an allowed pragma without its lines."""
    if name.endswith((".asm", ".inc")):
        return re.sub(r";[^\n]*", "", text)
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    for file, pragma in ALLOWED:
        if name == file:
            text = re.sub(r"#pragma aux %s =(?:[^\n]*\\\n)*[^\n]*\n" % pragma, "", text)
    return text


def faults(files):
    found = []
    for name, text in files.items():
        if name == MACRO:
            body = code(name, text)
            if MACRO_BODY not in body or not re.search(r"\n\s+sti\n", body):
                found.append(name + ": popf_if does not set IF")
            if not re.search(r"\bcli\n", body):
                found.append(name + ": popf_if does not clear IF")
        elif POPF.search(code(name, text)):
            found.append(name + ": popf")
    for name, restore in RESTORES:
        if restore not in files[name]:
            found.append(name + ": the restore is not by STI")
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parent.parent.parent)
    root = parser.parse_args().root
    names = [MACRO] + [path.relative_to(root).as_posix() for folder in FOLDERS
                       for path in sorted((root / folder).glob("*"))
                       if path.suffix.lower() in (".c", ".h", ".asm", ".inc")]
    files = {name: (root / name).read_text(encoding="ascii") for name in names}
    if faults(files):
        print("\n".join(faults(files)))
        return 1
    planted = [
        ("src/sound/rdcusnd.c", "if (f & 0x200) sti();", 'if (f) __asm("popf");'),
        ("src/sound/rdcubeep.c", '#pragma aux sti = "sti";', '#pragma aux sti = "popf";'),
        ("src/mouse/rdcumous.asm", "popf_if", "popf"),
        ("src/comm/rdcucomi.asm", "popf_if", "popf"),
        ("src/comm/rdcucoml.asm", "popf_if", "popfd"),
        ("src/comm/rdcucomm.c", "        com_on();\n", "        com_off();\n"),
        (MACRO, "        sti\n", "\n"),
        (MACRO, "%%off:  cli\n", "%%off:\n"),
    ]
    for name, old, new in planted:
        altered = dict(files)
        altered[name] = files[name].replace(old, new, 1)
        if old not in files[name] or not faults(altered):
            print(name, "altered copy not refused:", old)
            return 1
    print(f"irqkeep: {len(files)} files, no POPF closes a CLI; {len(planted)} altered copies refused")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
