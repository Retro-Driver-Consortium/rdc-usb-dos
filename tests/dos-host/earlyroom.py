#!/usr/bin/env python3
"""earlyroom.py - nothing uses RDCUDOS.SYS's early part after it is gone.

INIT's early part (src/dos/rdcudos.asm, early_begin to early_end; design record 0002, section 4.54)
lies in the part of the settings buffer that the workspace leaves. do_init's save of the CODE
template (init_code_copy, at s14_code_backup) writes over its end, and later the settings file's read
over as much as DOS returns. This
check assembles the shell with a listing and holds it to that:

- every instruction or datum outside the early part that names one of its labels lies in a routine
  of the list below, with the reason it runs before the save;
- the calls that lead there from do_init come before the first init_code_copy;
- the settings file's line reader reaches the key table on the first pass alone;
- an alias (an equ of an address that falls in the early part) and an address written as settbuf
  or mbrbuf with an offset are held to the same rules.

A write through a register, or a block operation that runs from the workspace into the early part,
is not followed. A planted reference after the save, and each other planted fault, must fail it. It prints the room
left in the early part's place.

Usage: python earlyroom.py --nasm NASM --src src/dos --include src/include --obj obj/dos \\
    --contract 0x28 --settings-count 8
"""
import argparse
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

# routine outside the early part -> the early labels it may name
ALLOWED = {
    # do_init's calls, held to their order below
    "do_init": {"rdcu_kbc_gate", "rdcu_ho_config", "s14_code_backup"},  # the save itself
    # print compares the address a caller handed it and reads nothing
    "print": {"msg_nokbc", "msg_ho_conflict", "msg_ho_win_range", "msg_ho_selector"},
    # called by rdcu_ini_options alone, on the first pass
    "ini_win_policy": {"rdcu_ho_memory"},
    "ini_emit": {"rdcu_ini_keys", "rdcu_ini_keys_end"},
    # past "cmp byte [ini_pass], 2 / jne .early" (held below)
    "ini_parse_line": {"rdcu_ini_keys", "rdcu_ini_keys_end"},
}
# routines outside the early part that only the listed routines call or jump to
ONLY_FROM = {
    "ini_win_policy": {"rdcu_ini_options"},
    "ini_emit": {"rdcu_ini_options"},
    "rdcu_ini_options": {"do_init"},
}
# do_init's calls that must come before the save
BEFORE_SAVE = ("rdcu_ini_options", "rdcu_ho_config", "rdcu_kbc_gate")

LINE = re.compile(r"^\s*\d+\s(?:([0-9A-F]{8})\s(\S+))?\s*(?:<\d+>\s)?(.*)$")
LABEL = re.compile(r"^\s*([A-Za-z_][\w.]*?)(?::|\s+(?:db|dw|dd|times|equ)\b)")


class Fault(Exception):
    pass


# the shell's build variants, each held to the same rules
VARIANTS = ((), ("-DRDCU_TEST_BUILD",), ("-DRDCU_TEST_HO19",),
            ("-DRDCU_TEST_HO19", "-DRDCU_TEST_HO20", "-DRDCU_WIN_TRACE"),
            ("-DRDCU_TEST_HO19", "-DRDCU_TEST_HO21"))
# the 0.8 shell alone has room for the Windows 9x boot link in its workspace
VARIANTS_08 = (("-DRDCU_WINBOOT=1", "-DRDCU_WINBOOT_ON=1"),)

EQU = re.compile(r"^\s*\d+\s+(?:<\d+>\s+)?([A-Za-z_]\w*)\s+equ\s+([^;]*)")
LOCAL_EQU = re.compile(r"^\s*\d+\s+(?:<\d+>\s+)?\.\w+:?\s+equ\s+([^;]*)")
BUFFERS = re.compile(r"\b(?:settbuf|mbrbuf)\b")
REGISTERS = {"ax", "bx", "cx", "dx", "si", "di", "bp", "eax", "ebx", "ecx", "edx", "esi", "edi", "ebp"}
WORDS = {"byte", "word", "dword", "near", "short", "far", "cs", "ds", "es", "ss", "fs", "gs"}


def addresses(source, symbols):
    """every address an operand of the line writes out with settbuf or mbrbuf in it, a register
    counted as 0; None for an operand that is not evaluated: another operator, or a name the
    map does not list, a local one among them"""
    parts = source.split(None, 1)
    for operand in parts[1].split(",") if len(parts) == 2 else ():
        if not BUFFERS.search(operand):
            continue

        def value(match):
            word = match.group(0)
            if word[0].isdigit():
                return str(int(word[:-1], 16) if word[-1] in "hH" else int(word, 0))
            if word in symbols:
                return str(symbols[word])
            return "0" if word.lower() in REGISTERS else "" if word.lower() in WORDS else "?"

        text = re.sub(r"\w+", value, operand).replace("[", " ").replace("]", " ").replace(":", " ").strip()
        # + - * << alone are evaluated, for the small offsets of one segment; anything else is refused
        if re.fullmatch(r"(?:[0-9+\-*() ]|<<)+", text):
            try:
                yield eval(text, {"__builtins__": {}})
            except (SyntaxError, TypeError):
                yield None
        else:
            yield None                  # nothing is passed over unread


def address_equates(equates, symbols):
    """the equs that stand for an address: they name a label, or an equ that does"""
    found, grew = set(), True
    while grew:
        grew = False
        for name, text in equates.items():
            words = set(re.findall(r"[A-Za-z_]\w*", text))
            if name not in found and words & ((set(symbols) - set(equates)) | found):
                found.add(name)
                grew = True
    return found


def assemble(a, src, work, defines=()):
    lst, mapfile = Path(work, "e.lst"), Path(work, "e.map")
    cmd = [a.nasm, "-f", "bin", "-I%s/" % src, "-I%s/" % a.include, "-I%s/" % a.obj,
           "-DRDCU_CONTRACT=%s" % a.contract, "-DRDHO_CORE_SETTING_COUNT=%s" % a.settings_count,
           "-DRDCU_API_V09=" + a.api_version, "--before", "[map symbols %s]" % mapfile.as_posix(),
           "-l", str(lst), *defines, "-o", str(Path(work, "e.sys")),
           str(Path(src, "rdcudos.asm"))]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        raise Fault("the shell does not assemble: " + r.stderr.strip()[:300])
    symbols = {}
    for row in mapfile.read_text().splitlines():
        cols = row.split()
        if len(cols) >= 2 and re.fullmatch(r"[0-9A-F]+", cols[0]):
            symbols.setdefault(cols[-1], int(cols[0], 16))
    return lst.read_text(errors="replace").splitlines(), symbols


def check(a, src, defines=()):
    with tempfile.TemporaryDirectory() as work:
        listing, symbols = assemble(a, src, work, defines)
    begin, end = symbols["early_begin"], symbols["early_end"]
    # the labels of the early part by address; a data label past it does not count
    # an equ is a plain number that may fall among the addresses, unless its text names one:
    # then it is an alias (s14_code_backup, the save itself, is one)
    equates = {m.group(1): m.group(2) for m in map(EQU.match, listing) if m}
    aliases = address_equates(equates, symbols)
    early = {n for n, v in symbols.items()
             if "." not in n and begin <= v < end and (n not in equates or n in aliases)}
    for name in ("rdcu_kbc_gate", "rdcu_ho_config", "rdcu_ini_keys"):
        if name not in early:
            raise Fault("%s is not in the early part" % name)
    # a local alias is not in the lists above: one that names a buffer or the early part is refused
    for line in listing:
        local = LOCAL_EQU.match(line)
        if local and set(re.findall(r"[A-Za-z_]\w*", local.group(1))) & (early | {"settbuf", "mbrbuf"}):
            raise Fault("a local alias of the early part or of a buffer before it: " + line.split(None, 1)[1].strip())
    routine, order, calls, parse, late = "", [], {}, [], []
    for line in listing:
        m = LINE.match(line)
        if not m:
            continue
        address, source = m.group(1), m.group(3).split(";")[0]
        label = LABEL.match(source)
        if label and not label.group(1).startswith(".") and label.group(1) in symbols:
            routine = label.group(1)
        if address is None:
            continue
        inside = begin <= int(address, 16) < end
        call = re.search(r"\b(?:call|j[a-z]+)\s+(?:near\s+|short\s+)?([A-Za-z_]\w*)", source)
        if call:
            calls.setdefault(call.group(1), set()).add(routine)
            if routine == "do_init":
                order.append(call.group(1))
        if routine == "rdcu_ini_late":
            late.append(source.strip())
        if routine == "ini_parse_line":
            parse.append(source.strip())
        if inside:
            continue
        for name in re.findall(r"[A-Za-z_]\w*", re.sub(r"'[^']*'", "", source)):
            if name in early and name not in ALLOWED.get(routine, ()):
                raise Fault("%s names %s, of INIT's early part: %s" % (routine, name, source.strip()))
        if not re.search(r"\btimes\b.*\bdb\s+0\s*$", source):   # padding alone
            for value in addresses(source.strip(), symbols):
                if value is None:
                    raise Fault("%s writes an address this check does not evaluate (numbers, listed symbols, + - * << only): %s"
                                % (routine, source.strip()))
                if begin <= value < end:
                    raise Fault("%s reaches into INIT's early part: %s" % (routine, source.strip()))
    for name, callers in ONLY_FROM.items():
        if not calls.get(name) or calls[name] - callers:
            raise Fault("%s is called from %s" % (name, sorted(calls.get(name, ()))))
    if calls.get("rdcu_ini_late", set()) != {"do_init"} or "mov byte [ini_pass], 2" not in late:
        raise Fault("rdcu_ini_late does not read the settings on the second pass")
    # the 0.8 shell saves no template: its first overwrite is the settings file's read
    first = "init_code_copy" if a.api_version == "1" else "rdcu_sett_load"
    if first not in order:
        raise Fault("do_init lost " + first)
    for name in BEFORE_SAVE:
        if order.count(name) != 1 or order.index(name) > order.index(first):
            raise Fault("do_init does not call %s once, before the save" % name)
    text = "\n".join(parse)
    split = re.search(r"cmp byte \[ini_pass\], 2\s*\njne \.early\n", text)
    if not split or "rdcu_ini_keys" in text[:text.find("\n.early:")]:
        raise Fault("ini_parse_line reaches the key table past the first pass")
    return symbols["mbrbuf"] - end


# (what, file, old, new): each planted fault must fail the check
FAULTS = (
    ("the early part called again, past the save or before the settings read", "rdcudos.asm",
     "        call rdcu_sett_load ", "        call rdcu_kbc_gate\n        call rdcu_sett_load "),
    ("the key table read after the save", "rdcudos.asm",
     "        call rdcu_sett_load ", "        mov si, rdcu_ini_keys\n        call rdcu_sett_load "),
    ("the policy's call gone from before the save", "rdcudos.asm",
     "        call rdcu_ho_config\n", "        nop\n"),
    ("the second pass run as the first", "rdcuinit.inc",
     "        mov byte [ini_pass], 2\n", "        mov byte [ini_pass], 1\n"),
    ("the early part's start written after the save", "rdcudos.asm",
     "        call rdcu_sett_load ", "        mov byte [early_begin], 0\n        call rdcu_sett_load "),
    ("an alias of the key table written after the save", "rdcudos.asm",
     ("early_end:\n", "        call rdcu_sett_load "),
     ("early_end:\nkeys_alias      equ rdcu_ini_keys + 2\n", "        mov byte [keys_alias], 0\n        call rdcu_sett_load ")),
    ("an offset from settbuf written after the save", "rdcudos.asm",
     "        call rdcu_sett_load ", "        mov byte [settbuf + 5000], 0\n        call rdcu_sett_load "),
    ("an alias of an alias written after the save", "rdcudos.asm",
     ("early_end:\n", "        call rdcu_sett_load "),
     ("early_end:\nkeys_alias      equ rdcu_ini_keys + 2\nkeys_again      equ keys_alias + 2\n",
      "        mov byte [keys_again], 0\n        call rdcu_sett_load ")),
    ("a bracketed offset from settbuf written after the save", "rdcudos.asm",
     "        call rdcu_sett_load ", "        mov byte [settbuf + (5000)], 0\n        call rdcu_sett_load "),
    ("a divided offset from settbuf written after the save", "rdcudos.asm",
     "        call rdcu_sett_load ", "        mov byte [settbuf + (10000 / 2)], 0\n        call rdcu_sett_load "),
    ("a shifted offset from settbuf written after the save", "rdcudos.asm",
     "        call rdcu_sett_load ", "        mov byte [settbuf + (2500 << 1)], 0\n        call rdcu_sett_load "),
    ("a name the guard cannot read beside settbuf", "rdcudos.asm",
     "        call rdcu_sett_load ", "%define skip_bytes 5000\n        mov byte [settbuf + skip_bytes / 1], 0\n        call rdcu_sett_load "),
    ("repeated pointers into the early part after it", "rdcudos.asm",
     "early_end:\n", "early_end:\nscratch_ptrs:   times 4 dw mbrbuf - 2048\n"),
    ("a local alias of the key table", "rdcudos.asm",
     "        call rdcu_sett_load ", ".scratch        equ rdcu_ini_keys + 2\n        mov byte [.scratch], 0\n        call rdcu_sett_load "),
    ("a second caller of the win policy", "rdcuinit.inc",
     "rdcu_ini_late:\n", "rdcu_ini_late:\n        call ini_win_policy\n"),
    ("the option names moved into the early part", "rdcudos.asm",
     "early_begin:\n", "early_begin:\n        rdcu_ini_option_names\n"),
)


def planted(a, src, what, name, old, new):
    with tempfile.TemporaryDirectory() as work:
        copy = Path(work, "dos")
        shutil.copytree(src, copy)
        path = copy / name
        text = path.read_text(encoding="latin-1")
        if name == "rdcudos.asm" and "rdcu_ini_option_names" in new:
            text = text.replace("        rdcu_ini_option_names\n", "")
            path.write_text(text, encoding="latin-1")
            inc = copy / "rdcuinit.inc"
            inc.write_text(inc.read_text(encoding="latin-1").replace("rdcu_ini_option_names\n", "", 1),
                           encoding="latin-1")
        for one, other in zip(*((old, new) if isinstance(old, tuple) else ((old,), (new,)))):
            assert text.count(one) == 1, (what, text.count(one))
            text = text.replace(one, other)
        path.write_text(text, encoding="latin-1")
        try:
            check(a, copy)
        except Fault as fault:
            if "does not assemble" in str(fault):
                raise AssertionError("%s: %s" % (what, fault))
            return str(fault)
    raise AssertionError("not caught: " + what)


def main():
    ap = argparse.ArgumentParser()
    for name in ("nasm", "src", "include", "obj", "contract", "settings-count"):
        ap.add_argument("--" + name, required=True)
    ap.add_argument("--api-version", choices=("0", "1"), default="1")
    a = ap.parse_args()
    try:
        for defines in VARIANTS + (VARIANTS_08 if a.api_version == "0" else ()):
            left_of = check(a, Path(a.src), defines)
            if not defines:
                left = left_of
    except Fault as fault:
        print("earlyroom: " + str(fault))
        return 1
    for what, name, old, new in FAULTS:
        planted(a, a.src, what, name, old, new)
    print("earlyroom: INIT's early part used before the save alone, %d planted faults refused, "
          "%d bytes left before mbrbuf" % (len(FAULTS), left))
    return 0


if __name__ == "__main__":
    sys.exit(main())
