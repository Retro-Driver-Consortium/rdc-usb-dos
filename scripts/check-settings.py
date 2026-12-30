#!/usr/bin/env python3
"""check-settings.py - the settings check (roadmap task 0.5; design record 0005, section 12).

Every switch and setting a driver reads is written by the installer and
documented in docs/using/ (AGENTS.md, "The rules that define this
repository"; question 13: "and"). What a driver reads is taken from its
source, so that a setting added in code and left out of the documents is
refused:

  The DOS driver's switches. The command line is read in exactly two
  routines, parse_cmdline (src/dos/rdcudos.asm) and rdcu_switches
  (src/dos/rdcuinit.inc); a third place that reads it is refused. A switch
  is read where one of them names it: in the table optab (its names are
  taken from the table), and in a line "; switch: /NAME" in the routine's
  own head, for the switches it compares by code. This is a guard, not a
  parse of assembly, and it fails closed. In the two routines every
  instruction must be one of a list a parser may hold (a macro's name, a
  name any %define or %macro under src/ gives, a data directive and a
  string instruction that compares memory are refused), any % outside
  quotes is refused (a directive, %[...] expansion, %+ and the like), and
  so is a line that is not an instruction or a label; and every constant
  operand is read: a quoted constant (', " or `, a backquoted one with its
  escapes, octal and \\x included), a number in every NASM form (prefixes
  0x 0h 0d 0t 0b 0y 0o 0q and $, suffixes h x d t b y o q, or plain
  decimal), a symbol defined by equ (a local .name, name: and name:equ
  included), %define, %xdefine, %idefine, %assign and their kinds anywhere
  under src/ in assembly, and arithmetic over them as NASM does it, in 64
  bits unsigned (>> and / unsigned, >>> and // signed); one that is none of
  these, a name defined twice differently and a macro's name are refused.
  A definition anywhere under src/ whose name holds an expansion (%[...],
  %+) is refused, and a name the preprocessor defines may stand in a
  parser only as a whole operand, read as a constant (so a define named
  as a register is not taken for the register). A single-line macro is
  expanded as text, again within its text, with no parentheses added, as
  the preprocessor does, and the size keywords are taken out of what it
  gives; a name written with NASM's $ escape is the name itself. This
  keeps the documents in step with the code as written; it is not a guard
  against code written to pass it, and what of the preprocessor it does
  not model (%rep, %if, multi-line macros with parameters, %use, context-
  local names) it does not see. A constant is decoded into
  its bytes, low byte first, a negative one in two's complement, and each run of printable bytes holding a letter must be a
  piece of a name declared in the routines or of a table name, when the
  other operand is memory (any), an 8-bit register, or the constant is
  above 255; a plain decimal with no letter in it, and a value of 255 or
  less against a 16- or 32-bit register, is a count. A name the check
  cannot follow is an address. The case folding and the separators the
  tokenizer tests are passed. What it cannot see: a letter built by
  arithmetic on registers, a letter of 255 or less moved to a 16- or 32-bit
  register and compared there, a letter that is a piece of a name declared
  for another switch, a letter read from memory the parsers address by a
  label (a table of letters other than optab), and a macro or a define in
  a file outside src/ (the driver includes none).

  The DOS settings file's keys come from src/dos/rdcusb-keys.txt.
  Its accepted rows have matching rows in the [RdcUsb] documentation.
  The INI drift check verifies the template Setup uses for those keys.

  The sound settings file's keys. The mixer settings file RDCUSND.VOL is INI
  text (design record 0035, section 5; question 834): a section
  [RdcUsbMixer.XXXXXXXX] for each device, and the keys of the table in
  src/common/rdcuini.c, whose rows a regex reads ({ "RdcUsbMixer...", ID }).
  Every such name under src/ must be a row of that table, or the section's
  prefix in rdcuini.h's RDCU_INI_SECTION define; a name in another place is
  refused, so that the parser's table stays the one list. Each key must be
  documented (a row of docs/using/dos-sound.md, with the section named there
  in a code span) and listed in scripts/settings/not-written.txt with its
  reason, the two programs writing it rather than the installer; an installer
  that writes a section RdcUsbMixer... is refused.

  The Windows 3.x wheel helper's settings. Every call of the profile
  functions in src/ (outside the installer) must name its section and key
  by two literals; each (section, key) is a setting read, with the default
  the call gives: a number, or a string (literals, or one name defined once
  in the file as a string of literals and assigned nowhere else). A call
  that names its section, key or default otherwise is refused: a name the
  check cannot read is not passed. A program that writes a setting
  (WriteProfileString, WritePrivateProfileString: the USB Tree's mouse
  speed) names its section and key by two literals in the same way; a
  call that does not is refused. The same holds for what the cores ask
  the DOS host for: in OsGetConfig every use of its parameter must be
  same(Name, "literal") or one of four recognized forms of its own
  bookkeeping, and any other use is refused. A read of Windows' own [sounds]
  section is no setting of this repository's and is passed over: Windows'
  SOUND driver defines its keys, and RDCUBEEP.DRV asks one by the name its
  caller gives (design record 0035, section 6; record 0001, section 5.3).

  The mixer settings Windows keeps in 386 enhanced mode (design record 0035,
  section 15) are SYSTEM.INI keys built for each device, so they are no
  literals. Their calls are passed in SINI_PROGRAMS alone, and only as
  (SINI_SECTION, key, ... SINI_FILE); the three names are defined once, in
  src/sound/rdcusini.h, the prefix there being the one place outside the
  parser's table that may spell it, and docs/using/dos-sound.md must name the
  section [rdcusnd.drv] in a code span.

Each setting read must then be
  - documented: a row of a table in docs/using whose first cell is its name
    in a code span (a switch as "/NAME", with ":n" where it takes a number;
    a key as the key; a variant such as /RTC:C in the text of its switch's
    row), and for a key its section named in a code span in the same
    document, its default there equal to the call's;
  - written by the installer (its source writes the key with ini_set, and
    the value written is a literal equal to the default the call gives; a
    value that is not a literal is refused unless the key is listed), or
    listed in
    scripts/settings/not-written.txt with the reason; a switch is "written"
    by the installer's /O, which passes the user's switches to the driver's
    line, and so every switch is listed; a list row for a setting the
    installer does write, or the driver does not read, is refused, so that
    the list stays exact.
And the other way: a row of the switch table or of the key table that no
driver reads is refused. Each setting a program writes must be documented:
a row of a table in docs/using whose first cell is its key in a code span,
its section named in a code span in the same document (design record 0024,
question 652).

Before any file is read the checks are run on small trees in memory, each
with the problem it must find, so that a check whose catching has not been
seen to work proves nothing by finding the tree clean.

The DOS UAS settings table is checked against the engine's defaults
when the class sources are available. --class-dir DIR selects the class
checkout or extracted source tree.

    python scripts/check-settings.py [--self-test] [--root DIR] [--class-dir DIR]

--self-test runs the cases only. --root checks another tree (default: this
repository). Exit 0 when nothing is refused, 1 otherwise. Run by both builds
before anything is built.

Written for this repository in Python, so that both builds run the same
check, on the approach of rdc-usb-windows's scripts/check-settings.ps1:
read, no code copied. Python 3.5 or later, standard library only; the
builds run it with -I -B.
"""

import os
import posixpath
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, ".."))

ASM_PARSER = "src/dos/rdcudos.asm"
INIT_PARSER = "src/dos/rdcuinit.inc"
SWITCH_DOC = "docs/using/dos-driver-switches.md"
KEY_DOC = "docs/using/win3-mouse.md"
# The document of each program that writes a profile setting: its key's row is held to be in
# it (design record 0024, question 652; the wheel helper reads the same key, whose row in
# KEY_DOC is the reader's, question 803)
COMM_PROFILE = "src/comm/rdcucomm.c"
COMM_DOC = "docs/using/win3-comm.md"
# The hardware overrides are Microsoft's existing SYSTEM.INI keys (Q853-854).
COMM_KEYS = {"COM%d%s" % (port, suffix): kind
             for port in range(1, 5)
             for suffix, kind in (("Base", "str"), ("Irq", "int"), ("FIFO", "int"))}
COMM_OVERRIDE_NAMES = {key.lower() for key in COMM_KEYS}
WRITER_DOC = {"src/wintools/rdcutree.c": "docs/using/usb-tree.md"}
INI_PARSER = "src/common/rdcuini.c"
INI_DEFS = "src/common/rdcuini.h"
SOUND_DOC = "docs/using/dos-sound.md"
DOS_INI_DOC = "docs/using/dos-settings-file.md"
DOS_INI_KEYS = "src/dos/rdcusb-keys.txt"
INSTALLER_DIR = "src/installer/"
INSTALLER_MAIN = "src/installer/rdcusetu.c"
NOT_WRITTEN = "scripts/settings/not-written.txt"
HOST_ANSWERED = "scripts/settings/host-answered.txt"
SERIAL_RX = ("RdcUsbSerialRxTransfers", "RdcUsbSerialRxSize")
HOST_FILE = "src/dos/rdcuos.c"
CLASS_PIN = "src/dos/class.commit"
UAS_ENGINE = "src/basic/uas/rdcuasxp.c"
PASSTHROUGH = "[/O switches...]"

# What the tokenizer itself tests, which is no switch: the separators, the
# digits of a number, the path separator of the driver's own path, and the
# letter range of its case folding.
PASS_LITERALS = {" ", "/", "-", "\\", "0", "9", "a", "z"}

SOURCE_EXT = (".c", ".h", ".asm", ".inc")
PROFILE_FUNCS = ("GetProfileInt", "GetProfileString", "GetPrivateProfileInt",
                 "GetPrivateProfileString", "WriteProfileString",
                 "WritePrivateProfileString")
# Windows' own INI sections that a driver reads and that are no setting of this
# repository's: WIN.INI's [sounds] entries, which Windows' SOUND driver defines
# and RDCUBEEP.DRV plays in real mode, asked by the key its caller names
# (design record 0035, section 6; record 0001, section 5.3)
WINDOWS_SECTIONS = ("sounds",)


def strip_asm(line):
    """The code of a NASM line: a comment after ';' outside quotes removed
    (NASM quotes with ', " and `)."""
    out = []
    q = None
    esc = False
    for ch in line:
        if q:
            out.append(ch)
            if q == "`" and esc:
                esc = False
            elif q == "`" and ch == "\\":
                esc = True
            elif ch == q:
                q = None
        elif ch in "'\"`":
            q = ch
            out.append(ch)
        elif ch == ";":
            break
        else:
            out.append(ch)
    return "".join(out).rstrip()


QUOTED = re.compile(r"'([^']*)'|\"([^\"]*)\"|`((?:[^`\\]|\\.)*)`")
ESCAPES = {"n": "\n", "t": "\t", "r": "\r", "e": "\x1b", "a": "\a", "b": "\b", "f": "\f", "v": "\v",
           "\\": "\\", "'": "'", '"': '"', "`": "`", "?": "?"}


class Unreadable(Exception):
    """A constant or an instruction this check does not decode."""


def unquote(m):
    """The characters of one NASM string or character constant; a
    backquoted one has its escapes decoded (\\n and the like, \\ooo octal of
    up to three digits, \\xHH, \\uHHHH, \\UHHHHHHHH); Unreadable for an
    escape it does not know."""
    if m.group(1) is not None:
        return m.group(1)
    if m.group(2) is not None:
        return m.group(2)
    s = m.group(3)
    out = []
    i = 0
    while i < len(s):
        c = s[i]
        if c != "\\":
            out.append(c)
            i += 1
            continue
        if i + 1 >= len(s):
            raise Unreadable("a backquoted constant ends in a backslash")
        d = s[i + 1]
        if d in "01234567":
            o = re.match(r"[0-7]{1,3}", s[i + 1:]).group(0)
            out.append(chr(int(o, 8) & 255))
            i += 1 + len(o)
        elif d == "x":
            h = re.match(r"[0-9A-Fa-f]{1,2}", s[i + 2:])
            if not h:
                raise Unreadable("a backquoted \\x escape with no digits")
            out.append(chr(int(h.group(0), 16)))
            i += 2 + len(h.group(0))
        elif d in "uU":
            n = 4 if d == "u" else 8
            h = s[i + 2:i + 2 + n]
            if not re.match(r"^[0-9A-Fa-f]{%d}$" % n, h):
                raise Unreadable("a backquoted \\%s escape without %d digits" % (d, n))
            out.append(chr(int(h, 16) & 255))
            i += 2 + n
        elif d in ESCAPES:
            out.append(ESCAPES[d])
            i += 2
        else:
            raise Unreadable("a backquoted escape \\%s the check does not decode" % d)
    return "".join(out)


def split_commas(s):
    """s split at the commas outside quotes and brackets."""
    parts = []
    cur = []
    q = None
    depth = 0
    esc = False
    for ch in s:
        if q:
            cur.append(ch)
            if q == "`" and esc:
                esc = False
            elif q == "`" and ch == "\\":
                esc = True
            elif ch == q:
                q = None
            continue
        if ch in "'\"`":
            q = ch
        elif ch == "[":
            depth += 1
        elif ch == "]":
            depth -= 1
        elif ch == "," and depth == 0:
            parts.append("".join(cur).strip())
            cur = []
            continue
        cur.append(ch)
    parts.append("".join(cur).strip())
    return [p for p in parts if p]


def instruction(code):
    """(mnemonic, [operands]) of a code line, or None for a line with no
    instruction (a label alone, a blank)."""
    code = re.sub(r"^\s*[A-Za-z_.$][\w.$]*:", " ", code)
    m = re.match(r"^\s*(?:(?:rep[a-z]*|lock|a16|a32|o16|o32)\s+)*([A-Za-z_%][A-Za-z0-9_]*)\b\s*(.*)$", code)
    if not m or not m.group(1):
        return None
    return m.group(1).lower(), split_commas(m.group(2))


def num_value(tok):
    """The value of a NASM number token in any of its forms (prefix 0x, 0h,
    0d, 0t, 0b, 0y, 0o, 0q or $ ; suffix h, x, d, t, b, y, o or q; or plain
    decimal; underscores allowed), or None."""
    t = tok.strip().lower().replace("_", "")
    try:
        if re.match(r"^[0-9][0-9a-f]*[hx]$", t):
            return int(t[:-1], 16)
        if re.match(r"^0[xh][0-9a-f]+$", t):
            return int(t[2:], 16)
        if re.match(r"^\$[0-9][0-9a-f]*$", t):
            return int(t[1:], 16)
        if re.match(r"^[0-9]+[dt]$", t):
            return int(t[:-1])
        if re.match(r"^0[dt][0-9]+$", t):
            return int(t[2:])
        if re.match(r"^[01]+[by]$", t):
            return int(t[:-1], 2)
        if re.match(r"^0[by][01]+$", t):
            return int(t[2:], 2)
        if re.match(r"^[0-7]+[oq]$", t):
            return int(t[:-1], 8)
        if re.match(r"^0[oq][0-7]+$", t):
            return int(t[2:], 8)
        if re.match(r"^[0-9]+$", t):
            return int(t)
    except ValueError:
        return None
    return None


ASM_NAME = r"[A-Za-z_.$?@][\w.$?@#~]*"


def asm_symbols(files):
    """{name: expression text or None} of every equ (local .name equ and
    name: equ included), %define, %xdefine, %idefine, %ixdefine, %assign and
    %iassign under src/ in assembly. A name defined twice with different
    texts, and a macro's name (%macro and its kinds, a %define with
    parameters, %defalias), are None: unreadable, refused where a parser
    uses them. The case-insensitive kinds are kept under the name in lower
    case with the key prefixed by '~i:', and every name of the preprocessor
    (a macro, a define, an assign) once more in lower case under '~m:'."""
    syms = {}

    def put(name, text):
        if name in syms and syms[name] != text:
            syms[name] = None
        else:
            syms[name] = text
    for path in sorted(files):
        if not path.startswith("src/") or not path.endswith((".asm", ".inc")):
            continue
        for n, ln in enumerate(files[path].split("\n")):
            code = strip_asm(ln.rstrip("\r"))
            # name equ x, name: equ x, name:equ x
            m = re.match(r"^\s*(%s)(?:\s*:\s*|\s+)equ(?![\w.$?@#~])\s*(.+)$" % ASM_NAME, code, re.I)
            if m:
                # $name is the name itself to the assembler
                put(norm_name(m.group(1)), m.group(2).strip())
                continue
            m = re.match(r"^\s*%\s*([A-Za-z]+)\b\s*(\S*)\s*(.*)$", code)
            if not m or m.group(1).lower() not in DEFINERS:
                continue
            kind = m.group(1).lower()
            token = m.group(2)
            nm = re.match(r"^(%s)(\()?" % ASM_NAME, token)
            if not nm or (not nm.group(2) and nm.group(1) != token):
                # %[...], %+ or any other expansion in the name: what it
                # defines cannot be known without the preprocessor
                syms["~bad:%s line %d: %s" % (path, n + 1, code.strip())] = None
                continue
            # the preprocessor matches a macro's name as written: %define $bl
            # is expanded for $bl, not for bl (NASM 3.02)
            name = nm.group(1)
            ci = kind.startswith("i")
            text = None
            if kind.lstrip("i") in ("define", "xdefine", "assign") and not nm.group(2):
                text = (token[len(name):] + " " + m.group(3)).strip()
            key = "~i:" + name.lower() if ci else name
            put(key, text)
            if kind.lstrip("i") in ("define", "xdefine"):
                # a single-line macro is put in as text, not as a value
                syms["~t:" + key] = True
            if kind.lstrip("i") not in ("define", "xdefine", "assign"):
                put("~i:" + name.lower(), None)
            syms["~m:" + name.lower()] = None
    return syms


def norm_name(name):
    """A NASM name with its escape taken off: $name is the name itself
    ($ followed by a digit is a number, and $ or $$ alone a place)."""
    if len(name) > 1 and name[0] == "$" and not name[1].isdigit() and name[1] != "$":
        return name[1:]
    return name


# Keywords that size an operand or qualify it; NASM reads them, and they are
# no value: they are taken out of a constant once its names are expanded.
QUALIFIERS = re.compile(r"\b(?:byte|word|dword|qword|tword|oword|yword|zword|short|near|far|strict|"
                        r"abs|rel|nosplit|to)\b", re.I)


def expand_text(expr, syms, state, depth=0):
    """expr with every name that is a single-line macro (%define and its
    kinds) replaced by its text, again within that text, as NASM's
    preprocessor does it: as text, with no parentheses added, so that
    %define A 1+1 makes A*3 the number 4. Quoted parts are left as they
    are. A name of the preprocessor that is no single-line macro with a
    text sets state["bad"]."""
    if depth > 16:
        state["bad"] = True
        return expr
    out = []
    pos = 0
    for m in list(QUOTED.finditer(expr)) + [None]:
        end = m.start() if m else len(expr)
        part = expr[pos:end]

        def rep(t):
            name = t.group(0)
            if name[0].isdigit():
                return name
            found, text, key = sym_lookup(name, syms, with_key=True)
            if not found or ("~t:" + key) not in syms:
                if found and text is None and ("~m:" + norm_name(name).lower()) in syms:
                    state["bad"] = True
                return name
            if text is None:
                state["bad"] = True
                return "0"
            return " " + expand_text(text, syms, state, depth + 1) + " "
        out.append(re.sub(r"[0-9][\w.$?@#~]*|[A-Za-z_$.?@][\w.$?@#~]*", rep, part))
        if m:
            out.append(m.group(0))
            pos = m.end()
    return "".join(out)


# The directives of NASM's preprocessor that define a name: a single-line
# macro, a multi-line macro, an assigned number, a string or a token.
DEFINERS = set("""define idefine xdefine ixdefine assign iassign macro imacro rmacro irmacro defalias idefalias
defstr idefstr deftok ideftok strcat strlen substr pathsearch""".split())


def bad_definitions(syms):
    """The preprocessor definitions under src/ whose name the check cannot
    read (an expansion in it)."""
    return sorted(k[5:] for k in syms if k.startswith("~bad:"))


def sym_lookup(name, syms, with_key=False):
    """(found, text or None) of a name in syms: exactly, then as a
    case-insensitive definition, then, for a qualified local name
    (routine.local), as the local name alone; the name's $ escape taken
    off when the name as written is not found. with_key adds the key it
    was found under."""
    key = None
    for nm in (name, norm_name(name)):
        if nm in syms:
            key = nm
        elif "~i:" + nm.lower() in syms:
            key = "~i:" + nm.lower()
        else:
            i = nm.find(".", 1)
            if i > 0 and nm[i:] in syms:
                key = nm[i:]
        if key is not None:
            break
    r = (key is not None, syms[key] if key is not None else None)
    return r + (key,) if with_key else r


def macro_names(syms):
    """The names, in lower case, that a line of assembly may not use as its
    instruction: every macro and every defined name of the preprocessor."""
    out = set()
    for k in syms:
        if k.startswith("~m:"):
            out.add(k[3:])
    return out


def eval_expr(expr, syms, depth=0):
    """(value, status) of an operand expression: quoted constants as NASM
    makes them, numbers in every form, the symbols of syms followed,
    arithmetic over them. status "ok" with the integer; "label" when a name
    the check cannot follow is in it (an address); "bad" when a number or an
    expression is not one it reads (refused by the caller)."""
    if depth > 8:
        return None, "bad"

    def q(m):
        s = unquote(m)
        v = 0
        for i, c in enumerate(s[:8]):
            v |= (ord(c) & 255) << (8 * i)
        return str(v)
    state = {"label": False, "bad": False}
    expr = expand_text(expr, syms, state)
    if state["bad"]:
        return None, "bad"
    e = QUOTED.sub(q, expr)
    e = QUALIFIERS.sub(" ", e)

    def ident(m):
        name = m.group(0)
        found, text = sym_lookup(name, syms)
        if found and text is None:
            state["bad"] = True
            return "0"
        if found:
            v, st = eval_expr(text, syms, depth + 1)
            if st == "ok":
                return "(%d)" % v
            state["label" if st == "label" else "bad"] = True
            return "0"
        v = num_value(name)
        if v is not None:
            return str(v)
        if name[0].isdigit() or re.match(r"^\$[0-9]", name):
            state["bad"] = True
            return "0"
        state["label"] = True
        return "0"
    e = re.sub(r"[A-Za-z_$.0-9][A-Za-z_$.0-9]*", ident, e)
    if state["bad"]:
        return None, "bad"
    if not re.match(r"^[0-9\s+\-*/()<>&|~^%!]*$", e) or not e.strip():
        return None, "bad"
    if state["label"]:
        return None, "label"
    v = nasm_arith(e)
    if v is None:
        return None, "bad"
    return v, "ok"


M64 = (1 << 64) - 1
ARITH_TOKEN = re.compile(r"\s*(\d+|<<<|>>>|<<|>>|//|[-+*/&|^~!()])")
# NASM's binary operators, loosest first (the NASM manual, "Expressions");
# the comparisons, the logical operators, ?: and the modulo operators are
# not read, and an expression holding one is refused.
LEVELS = [("|",), ("^",), ("&",), ("<<", ">>", "<<<", ">>>"), ("+", "-"), ("*", "/", "//")]


def nasm_arith(e):
    """The value NASM makes of an expression of decimal numbers, parentheses
    and its operators, as a 64-bit unsigned number, every step reduced as
    NASM does: / divides and >> shifts unsigned, // divides and >>> shifts
    signed, << and <<< shift left; None for anything it does not read (an
    operator not listed, a division by zero, a shift of 64 or more)."""
    toks = []
    pos = 0
    e = e.rstrip()
    while pos < len(e):
        m = ARITH_TOKEN.match(e, pos)
        if not m:
            return None
        toks.append(m.group(1))
        pos = m.end()
    if not toks:
        return None

    def signed(x):
        return x - (1 << 64) if x >> 63 else x

    def binop(op, a, b):
        if op == "|":
            return a | b
        if op == "^":
            return a ^ b
        if op == "&":
            return a & b
        if op in ("<<", "<<<", ">>", ">>>"):
            if b >= 64:
                raise ValueError("shift")
            if op in ("<<", "<<<"):
                return (a << b) & M64
            if op == ">>":
                return a >> b
            return (signed(a) >> b) & M64
        if op == "+":
            return (a + b) & M64
        if op == "-":
            return (a - b) & M64
        if op == "*":
            return (a * b) & M64
        if b == 0:
            raise ValueError("division by zero")
        if op == "/":
            return a // b
        sa, sb = signed(a), signed(b)
        q = abs(sa) // abs(sb)
        return (q if (sa < 0) == (sb < 0) else -q) & M64

    def level(i, k):
        if k == len(LEVELS):
            return unary(i)
        a, i = level(i, k + 1)
        while i < len(toks) and toks[i] in LEVELS[k]:
            op = toks[i]
            b, i = level(i + 1, k + 1)
            a = binop(op, a, b)
        return a, i

    def unary(i):
        if i >= len(toks):
            raise ValueError("end")
        t = toks[i]
        if t == "-":
            a, i = unary(i + 1)
            return (-a) & M64, i
        if t == "+":
            return unary(i + 1)
        if t == "~":
            a, i = unary(i + 1)
            return (~a) & M64, i
        if t == "!":
            a, i = unary(i + 1)
            return (0 if a else 1), i
        if t == "(":
            a, i = level(i + 1, 0)
            if i >= len(toks) or toks[i] != ")":
                raise ValueError("parenthesis")
            return a, i + 1
        if t.isdigit():
            return int(t) & M64, i + 1
        raise ValueError("token")
    try:
        v, i = level(0, 0)
    except (ValueError, RecursionError):
        return None
    if i != len(toks):
        return None
    return v


def letter_pieces(v):
    """The runs of printable bytes of a number, low byte first, that hold a
    letter, as text: how NASM makes 'pool' of 706F6F6Ch. A byte that is not
    printable ends a run. A negative value is read as NASM stores it, in
    two's complement (its low bytes are those an instruction compares)."""
    if v is None:
        return []
    if v < 0:
        v &= (1 << 64) - 1
    bs = []
    while v:
        bs.append(v & 255)
        v >>= 8
    runs = []
    cur = []
    for b in bs + [0]:
        if 0x20 <= b <= 0x7E:
            cur.append(chr(b))
        else:
            if cur:
                runs.append("".join(cur))
            cur = []
    return [r for r in runs if any(c.isalpha() for c in r)]


REGS8 = set("al ah bl bh cl ch dl dh".split())
REGS = REGS8 | set("ax bx cx dx si di bp sp eax ebx ecx edx esi edi ebp esp cs ds es fs gs ss".split())
SIZES = re.compile(r"^(?:byte|word|dword|qword|short|near|far|strict|to)\s+", re.I)

# The instructions the two parsers may hold. Anything else, a macro's name
# included, is refused: a macro can expand to a comparison the check does
# not see.
MNEMONICS = set("""mov movzx movsx lea add adc sub sbb inc dec neg not and or xor test cmp shl shr sar sal rol ror rcl rcr
mul imul div idiv push pop pushad popad pushf popf pushfd popfd jmp call ret retf iret int loop loope loopne cld std clc stc
cli sti nop lodsb lodsw lodsd stosb stosw stosd xchg cbw cwd cdq cwde bt bts btr btc bsf bsr setz setnz sete setne seta setb
les lds lss lfs lgs jcxz jecxz""".split())
JUMP = re.compile(r"^(?:j[a-z]+|loop[a-z]*|call|ret[a-z]*|iret[a-z]*|int)$")


def parser_line(code, syms):
    """(letters compared or tested, problems) of one code line of a parser
    routine, failing closed.

    What is read: a quoted constant (', " or `), a number in any NASM form,
    a symbol (equ, %define, %assign) and arithmetic over them. A constant
    operand is decoded into its bytes, low byte first, and each run of
    printable bytes holding a letter is a letter compared, when the other
    operand is memory, an 8-bit register, or the constant is above 255 (a
    value of 255 or less against a 16- or 32-bit register, or alone, is a
    count). What is refused: an instruction that is not in the list of the
    instructions a parser holds (a macro's name too), a data directive, a
    string instruction that compares memory with memory, and a constant of
    a form not read. A name the check cannot follow is an address. Any %
    outside quotes is refused (a directive, %[...] expansion, %+, %$, %%,
    and the modulo operators with them), and so is a line it cannot split
    into an instruction and its operands, and an instruction whose name is
    a macro's or a defined name's anywhere under src/, in either case."""
    unquoted = QUOTED.sub("''", code)
    if "%" in unquoted:
        return [], ["a directive or a macro in a parser (the preprocessor's %% included): %s" % code.strip()]
    ins = instruction(code)
    if ins is None:
        if re.sub(r"^\s*%s:" % ASM_NAME, "", code).strip():
            return [], ["a line the check cannot read in a parser: %s" % code.strip()]
        return [], []
    mn, ops = ins
    problems = []
    if mn == "ini_mark" and re.fullmatch(r"ini_mark\s+RDCU_INI_[A-Z0-9]+_ID(?:,\s*eax)?", code.strip()):
        return [], []
    if mn in ("db", "dw", "dd", "dq", "resb", "resw", "resd", "times", "equ", "align", "incbin"):
        return [], ["a directive or a macro in a parser: %s" % code.strip()]
    head = re.sub(r"^\s*%s:" % ASM_NAME, " ", code).lower()
    prefixes = re.findall(r"\w+", head[:head.find(mn)])
    macros = macro_names(syms)
    if mn in macros or any(p in macros for p in prefixes):
        return [], ["an instruction that is not one a parser may hold, or a macro: %s "
                    "(a name the preprocessor defines)" % code.strip()]
    if mn in ("cmpsb", "cmpsw", "cmpsd", "scasb", "scasw", "scasd", "movsb", "movsw", "movsd"):
        return [], ["a string instruction that compares or moves memory in a parser: %s" % code.strip()]
    if not (mn in MNEMONICS or JUMP.match(mn)):
        return [], ["an instruction that is not one a parser may hold, or a macro: %s" % code.strip()]
    # A name the preprocessor defines is expanded before the instruction is
    # read: one that stands for a register (%define bl 'x') would be taken
    # for that register. Such a name may stand only as a whole operand,
    # which is then read as a constant through its definition.
    whole = set(SIZES.sub("", op).strip() for op in ops)
    forced = set()
    for op in ops:
        for t in re.findall(ASM_NAME, QUOTED.sub("''", op)):
            if t.lower() not in macros and norm_name(t).lower() not in macros:
                continue
            if t not in whole:
                return [], ["a name the preprocessor defines, used in a parser other than as a whole "
                            "constant: %s (in %s)" % (t, code.strip())]
            forced.add(t)
    if JUMP.match(mn) and mn != "int":
        if forced:
            return [], ["a name the preprocessor defines, as a jump's target in a parser: %s" % code.strip()]
        return [], []
    out = []
    kinds = []
    for op in ops:
        o = SIZES.sub("", op).strip()
        if o in forced:
            st = {"bad": False}
            x = expand_text(o, syms, st)
            if "[" in QUOTED.sub("''", x) or "," in QUOTED.sub("''", x):
                return [], ["a name the preprocessor defines that stands for a memory operand or more "
                            "than one operand, in a parser: %s" % code.strip()]
            # a text that cannot be expanded is left to the constant's own
            # reading, which refuses it
            kinds.append(("const", o if st["bad"] else x.strip()))
        elif "[" in o:
            kinds.append(("mem", o))
        elif o.lower() in REGS:
            kinds.append(("reg8" if o.lower() in REGS8 else "reg", o))
        else:
            kinds.append(("const", o))
    for i, (k, o) in enumerate(kinds):
        if k != "const":
            continue
        if QUOTED.search(o):
            try:
                for m in QUOTED.finditer(o):
                    out.append(unquote(m))
            except Unreadable as e:
                problems.append("%s: %s" % (e, code.strip()))
                continue
        try:
            v, st = eval_expr(o, syms)
        except Unreadable as e:
            problems.append("%s: %s" % (e, code.strip()))
            continue
        if st == "label":
            continue
        if st != "ok":
            problems.append("a constant the check cannot read: %s (in %s)" % (o, code.strip()))
            continue
        if re.match(r"^\d+$", o) and v <= 65535 and not any(letter_pieces(v)):
            continue
        if v < 0:
            # NASM stores it in two's complement: its low byte is what an
            # 8-bit compare reads
            v &= (1 << 64) - 1
        others = [kk for j, (kk, oo) in enumerate(kinds) if j != i]
        decode = v > 255 or "mem" in others or "reg8" in others
        if decode:
            out.extend(letter_pieces(v))
    return out, problems


def routine(lines, label):
    """The lines of one routine: from its label to the next line that starts
    in column 1 with a name that is not a local label; None if absent."""
    start = None
    for i, ln in enumerate(lines):
        if re.match(r"^%s:" % re.escape(label), ln):
            start = i
            break
    if start is None:
        return None
    end = len(lines)
    for j in range(start + 1, len(lines)):
        if re.match(r"^[A-Za-z_][A-Za-z0-9_]*", lines[j]):
            end = j
            break
    # the routine ends at its last return or jump: what follows up to the next
    # name (an alignment, the data of the next one) is not code of the routine
    last = end
    for j in range(end - 1, start, -1):
        ins = instruction(strip_asm(lines[j]))
        if ins is not None and (ins[0] in ("ret", "retf", "iret", "jmp")):
            last = j + 1
            break
    return lines[start:last]


def decl_pieces(name):
    """The text a comparison may hold for a declared switch: its name with
    ':n' reduced to the colon, upper-case."""
    base = name.lstrip("/")
    if base.endswith(":n"):
        base = base[:-1]
    return base.upper()


def read_parser(text, label, problems, where, syms):
    """(declared names, letters compared or tested) of one parser routine;
    what the guard refuses goes into problems."""
    lines = text.split("\n")
    body = routine([l.rstrip("\r") for l in lines], label)
    if body is None:
        problems.append("%s: the routine %s is not found; the switches it reads cannot be taken" % (where, label))
        return [], []
    declared = []
    literals = []
    gated = False
    for ln in body:
        directive = strip_asm(ln).strip()
        if label == "rdcu_switches" and directive == "%if RDCU_API_V09" and not gated:
            gated = True
            continue
        if gated and directive == "%endif":
            gated = False
            continue
        m = re.match(r"^\s*;\s*switch:\s*(/[A-Za-z0-9]+(?::[A-Za-z0-9]+)?)\s*$", ln)
        if m:
            declared.append(m.group(1))
        lits, probs = parser_line(strip_asm(ln), syms)
        literals.extend(lits)
        for p in probs:
            problems.append("%s (%s): %s" % (where, label, p))
    if gated:
        problems.append("%s (%s): unterminated RDCU_API_V09 guard" % (where, label))
    return declared, literals


def switches_of(files, problems):
    """All the switches the DOS driver reads: {name: kind}, kind "table" or
    "code"."""
    found = {}
    asm = files.get(ASM_PARSER)
    init = files.get(INIT_PARSER)
    if asm is None or init is None:
        problems.append("the DOS driver's parser files are missing (%s, %s)" % (ASM_PARSER, INIT_PARSER))
        return found
    # the tables' names: optab (the first options word) and optab2 (the second)
    alines = [l.rstrip("\r") for l in asm.split("\n")]
    tab = []
    for label in ("optab:", "optab2:", "optab3:"):
        in_tab = False
        for ln in alines:
            code = strip_asm(ln)
            if re.match(r"^%s" % re.escape(label), ln):
                in_tab = True
                continue
            if in_tab:
                m = re.match(r"^\s*ini_flag\s+\w+\s*,\s*([A-Za-z0-9]+)\s*$", code)
                if not m:
                    m = re.match(r"^\s*db\s+'([A-Za-z0-9]+)'\s*,\s*0\s*$", code)
                if m:
                    tab.append(m.group(1))
                    continue
                if re.match(r"^\s*dd\s+0\s*$", code):
                    break
                if re.match(r"^\s*dd\s+\w+\s*$", code):
                    continue
                if code.strip():
                    problems.append("%s: %s holds a line the check cannot read: %s"
                                    % (ASM_PARSER, label.rstrip(":"), code.strip()))
    if not tab:
        problems.append("%s: no switch table optab found" % ASM_PARSER)
    for n in tab:
        found["/" + n] = "table"
    syms = asm_symbols(files)
    for b in bad_definitions(syms):
        problems.append("a definition of the preprocessor whose name the check cannot read (an expansion "
                        "in it), so that what the parsers' names stand for is not known: %s" % b)
    d1, l1 =read_parser(asm, "parse_cmdline", problems, ASM_PARSER, syms)
    d2, l2 = read_parser(init, "rdcu_switches", problems, INIT_PARSER, syms)
    declared = d1 + d2
    for d in declared:
        found[d] = "code"
    names = [decl_pieces(d) for d in declared] + [n.upper() for n in tab]
    for lit in l1 + l2:
        if lit in PASS_LITERALS or lit == "":
            continue
        u = lit.upper()
        if not any(u in n for n in names):
            problems.append("a switch is compared by code that no line '; switch:' declares: '%s' "
                            "(the parsers' own routines, %s and %s)" % (lit, ASM_PARSER, INIT_PARSER))
    for d in declared:
        p = decl_pieces(d)
        if not any(lit.upper() in p for lit in l1 + l2 if lit not in PASS_LITERALS and lit != ""):
            problems.append("%s is declared as read, and no comparison in the parsers holds a piece of it" % d)
    # no third reader of the command line
    for path in sorted(files):
        if not path.startswith("src/dos/") or not path.endswith((".asm", ".inc")):
            continue
        ls = [l.rstrip("\r") for l in files[path].split("\n")]
        for i, ln in enumerate(ls):
            code = strip_asm(ln)
            if not re.search(r"\bcmdline\b", code):
                continue
            if re.match(r"^cmdline\s+d[dwb]\b", code):
                continue
            if re.match(r"^\s*mov\s+\[cmdline\]\s*,", code):
                continue
            if re.match(r"^\s*les\s+\w+\s*,\s*\[cmdline\]\s*$", code):
                if (path == ASM_PARSER and routine_has(alines, "parse_cmdline", i)) or \
                        (path == INIT_PARSER and
                         (routine_has(ls, "rdcu_switches", i) or
                          routine_has(ls, "rdcu_ini_options", i))):
                    continue
            problems.append("%s line %d reads the command line outside the two parsers: %s" % (path, i + 1, code.strip()))
    return found


def routine_has(lines, label, index):
    body = routine(lines, label)
    if body is None:
        return False
    for i, ln in enumerate(lines):
        if re.match(r"^%s:" % re.escape(label), ln):
            return i <= index < i + len(body)
    return False


def c_code(text):
    """C source with comments blanked (the line count kept) and the strings
    left."""
    out = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == '"':
            j = i + 1
            while j < n and text[j] != '"':
                if text[j] == "\\":
                    j += 1
                j += 1
            out.append(text[i:j + 1])
            i = j + 1
        elif c == "'":
            j = i + 1
            while j < n and text[j] != "'":
                if text[j] == "\\":
                    j += 1
                j += 1
            out.append(text[i:j + 1])
            i = j + 1
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("".join(ch if ch == "\n" else " " for ch in text[i:j]))
            i = j
        elif text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        else:
            out.append(c)
            i += 1
    return "".join(out)


LIT1 = r'"(?:[^"\\\n]|\\.)*"'
C_ESC = {"n": "\n", "t": "\t", "r": "\r", "\\": "\\", '"': '"', "'": "'"}


def c_unescape(body):
    """The characters of a C string literal's body; ValueError for an escape
    this check does not decode."""
    out = []
    i = 0
    while i < len(body):
        c = body[i]
        if c == "\\":
            if i + 1 >= len(body) or body[i + 1] not in C_ESC:
                raise ValueError("escape")
            out.append(C_ESC[body[i + 1]])
            i += 2
            continue
        out.append(c)
        i += 1
    return "".join(out)


def c_literal_value(arg):
    """Decode adjacent ordinary C string literals, or return None."""
    if re.fullmatch(r"(?:\s*%s)+\s*" % LIT1, arg):
        try:
            return "".join(c_unescape(m[0][1:-1]) for m in re.finditer(LIT1, arg))
        except ValueError:
            pass
    return None


def c_string_constant(text, name):
    """Resolve a char array or pointer initialized once from literals."""
    defs = list(re.finditer(
        r"\bchar\s+(?:const\s+)?(?:\*\s*(?:const\s+)?)?%s\s*(?:\[[^\]]*\])?\s*=\s*((?:\s*%s)+)\s*;"
        % (name, LIT1), text))
    assigns = len(re.findall(r"\b%s\s*(?:\[[^\]]*\])?\s*=(?!=)" % name, text))
    if len(defs) == 1 and assigns == 1:
        return c_literal_value(defs[0][1])
    return None


def c_string_of(text, arg, path, problems, what):
    """Resolve a profile default or report why the check cannot read it."""
    arg = arg.strip()
    value = c_literal_value(arg)
    if value is not None:
        return value
    if re.fullmatch(r"(?:\s*%s)+" % LIT1, arg):
        problems.append("%s: the default of %s has an escape the check does not read" % (path, what))
    elif re.fullmatch(r"[A-Za-z_]\w*", arg):
        value = c_string_constant(text, arg)
        if value is not None:
            return value
        problems.append("%s: the default of %s is %s, which is not defined once in the file as a string of literals "
                        "and assigned nowhere else; a default the check cannot read is not passed" % (path, what, arg))
    else:
        problems.append("%s: the default of %s is not a string literal or one name the check can read; "
                        "a default the check cannot read is not passed" % (path, what))
    return None


def comm_probe_guard(text, probes):
    """Require the zero-default probe to run only on the first result's sentinel."""
    (first, first_end), (second, second_end) = probes
    if first_end is None or second_end is None:
        return False
    assignment = re.search(r"\b([A-Za-z_]\w*)\s*=\s*$", text[:first])
    if not assignment:
        return False
    var = re.escape(assignment[1]) + r"\b"
    bridge = text[first_end:second]
    after = text[second_end:]
    return bool(
        (re.fullmatch(r";\s*if\s*\(\s*" + var + r"\s*==\s*0[xX][fF]{4}[uU]\s*&&\s*", bridge)
         and re.match(r"\s*==\s*0\s*\)\s*return\s+0\s*;", after))
        or (re.fullmatch(r";\s*return\s+" + var + r"\s*==\s*-\s*1\s*\?\s*", bridge)
            and re.match(r"\s*:\s*" + var + r"\s*;", after))
    )


def keys_read(files, problems):
    """The profile settings the drivers read: {(section, key): (kind,
    default)}, kind "int" or "str"."""
    found = {}
    comm_defaults = {}
    comm_probes = {}
    text_comm = c_code(files.get(COMM_PROFILE, ""))
    literal = r'"((?:[^"\\\n]|\\.)*)"'
    call = re.compile(r"\b(%s)\s*\(" % "|".join(PROFILE_FUNCS))
    exact = re.compile(r"\b(Get(?:Private)?Profile(?:Int|String))\s*\(\s*%s\s*,\s*%s\s*,\s*((?:\s*%s)+|[A-Za-z_]\w*|-?\d+)\s*[,)]"
                       % (literal, literal, LIT1))
    profile_file = r'\s*((?:\s*%s)+|[A-Za-z_]\w*)\s*\)' % LIT1
    # The string call has a buffer and size before the file argument.
    comm_tail = {
        "int": re.compile(profile_file),
        "str": re.compile(r"\s*\w+\s*,\s*(?:\d+|sizeof\s*\(\s*\w+\s*\))\s*," + profile_file),
    }
    for path in sorted(files):
        if path.startswith(INSTALLER_DIR) or not path.startswith("src/") or not path.endswith(SOURCE_EXT):
            continue
        if path.endswith((".asm", ".inc")):
            code = "\n".join(strip_asm(l) for l in files[path].split("\n"))
            if re.search(r"GetProfile|GetPrivateProfile|WriteProfile", code):
                problems.append("%s: assembly calls a profile function; the check reads C only" % path)
            continue
        text = text_comm if path == COMM_PROFILE else c_code(files[path])
        good = set(m.start() for m in WRITE_CALL.finditer(text))
        # Windows' own sections: a read of one is no setting of a driver (a
        # write stays the check's, keys_written)
        win = re.compile(r"\b(?:GetProfileInt|GetProfileString|GetPrivateProfileInt|GetPrivateProfileString)"
                         r"\s*\(\s*\"(%s)\"\s*," % "|".join(WINDOWS_SECTIONS))
        good |= set(m.start() for m in win.finditer(text))
        if path in SINI_PROGRAMS:
            good |= set(m.start() for m in SINI_CALL.finditer(text))
        for m in exact.finditer(text):
            fn, sec, key, arg = m.group(1), m.group(2), m.group(3), m.group(4).strip()
            good.add(m.start())
            what = "[%s] %s" % (sec, key)
            if sec in WINDOWS_SECTIONS:
                continue
            if path == COMM_PROFILE and sec == "386Enh" and key in COMM_KEYS:
                kind = COMM_KEYS[key]
                comm_defaults.setdefault(key, []).append(arg)
                api = "GetPrivateProfileInt" if kind == "int" else "GetPrivateProfileString"
                tail = comm_tail[kind].match(text, m.end())
                if kind == "int":
                    comm_probes.setdefault(key, []).append((m.start(), tail.end() if tail else None))
                if fn != api or text[m.end() - 1] != "," or not tail:
                    problems.append("%s: %s must use %s with SYSTEM.INI" % (path, what, api))
                elif c_string_of(text, tail[1], path, problems, what) != "SYSTEM.INI":
                    problems.append("%s: %s must read SYSTEM.INI" % (path, what))
                continue
            if not key.startswith("RdcUsb") or not sec.startswith("RdcUsb"):
                problems.append("%s: a profile setting not named RdcUsb...: [%s] %s" % (path, sec, key))
            if fn.endswith("Int"):
                if not re.match(r"^-?\d+$", arg):
                    problems.append("%s: the default of %s is not a number; a default the check cannot read is not passed" % (path, what))
                    continue
                default = ("int", arg)
            else:
                s = c_string_of(text, arg, path, problems, what)
                if s is None:
                    continue
                default = ("str", s)
            if (sec, key) in found and found[(sec, key)] != default:
                problems.append("%s: [%s] %s is read with two defaults" % (path, sec, key))
            found[(sec, key)] = default
        for m in call.finditer(text):
            if m.start() not in good:
                problems.append("%s: a call of %s whose section, key and default are not literals the check can read; "
                                "a name the check cannot read is not passed" % (path, m.group(1)))
    for key, defaults in sorted(comm_defaults.items()):
        kind = COMM_KEYS[key]
        expected = ['""'] if kind == "str" else ["-1", "0"]
        if defaults != expected:
            problems.append("%s: [386Enh] %s has unexpected profile defaults" % (COMM_PROFILE, key))
        elif kind == "int" and not comm_probe_guard(text_comm, comm_probes[key]):
            problems.append("%s: [386Enh] %s must guard the second probe with the -1 sentinel"
                            % (COMM_PROFILE, key))
        found[("386Enh", key)] = kind, "" if kind == "str" else "-1 / 0"
    return found


LITERAL = r'"((?:[^"\\\n]|\\.)*)"'
WRITE_CALL = re.compile(r"\b(Write(?:Private)?ProfileString)\s*\(\s*%s\s*,\s*%s\s*," % (LITERAL, LITERAL))


def keys_written(files, problems):
    """The profile settings the programs write: {(section, key): path}. A call
    whose section and key are not two literals is refused by keys_read."""
    out = {}
    for path in sorted(files):
        if path.startswith(INSTALLER_DIR) or not path.startswith("src/") or not path.endswith((".c", ".h")):
            continue
        for m in WRITE_CALL.finditer(c_code(files[path])):
            sec, key = m.group(2), m.group(3)
            if not key.startswith("RdcUsb") or not sec.startswith("RdcUsb"):
                problems.append("%s: a profile setting not named RdcUsb...: [%s] %s" % (path, sec, key))
            out.setdefault((sec, key), path)
    return out


INI_ROW = re.compile(r'\{\s*"(RdcUsbMixer[.A-Za-z0-9]*)"\s*,\s*\w+\s*\}')
INI_LIT = re.compile(r'"(RdcUsbMixer[.A-Za-z0-9]*)"')
INI_PREFIX = "RdcUsbMixer."
SINI_DEFS = "src/sound/rdcusini.h"
SINI_PROGRAMS = ("src/sound/rdcusnd.c", "src/wintools/rdcumix.c")
SINI_CALL = re.compile(r"\b(?:Get|Write)PrivateProfileString\s*\(\s*SINI_SECTION\s*,\s*key\s*,[^;]*?\bSINI_FILE\s*\)")
SINI_DEFINES = {"SINI_SECTION": "rdcusnd.drv", "SINI_FILE": "system.ini", "SINI_PREFIX": INI_PREFIX}


def ini_keys(files, problems):
    """The sound settings file's keys, from the parser's table
    (src/common/rdcuini.c), and every other place under src/ that names one."""
    out = []
    text = files.get(INI_PARSER)
    if text is None:
        problems.append("%s is missing; the sound settings file's keys cannot be taken" % INI_PARSER)
        return out
    code = c_code(text)
    for line in code.split("\n"):
        m = INI_ROW.search(line)
        if not m:
            continue
        if m.group(1) in out:
            problems.append("%s: the key %s is in its table twice" % (INI_PARSER, m.group(1)))
        out.append(m.group(1))
    if not out:
        problems.append("%s: no key table found (a row { \"RdcUsbMixer...\", ID })" % INI_PARSER)
    prefix_defs = 0
    for path in sorted(files):
        if not path.startswith("src/") or not path.endswith(SOURCE_EXT):
            continue
        if path.endswith((".asm", ".inc")):
            body = "\n".join(strip_asm(l) for l in files[path].split("\n"))
        else:
            body = c_code(files[path])
        for n, line in enumerate(body.split("\n"), 1):
            for lit in INI_LIT.findall(line):
                if path == INI_PARSER and INI_ROW.search(line):
                    continue
                if path == INI_DEFS and lit == INI_PREFIX and re.search(r"#define\s+RDCU_INI_SECTION\b", line):
                    prefix_defs += 1
                    continue
                if path == SINI_DEFS and lit == INI_PREFIX and re.search(r"#define\s+SINI_PREFIX\b", line):
                    continue
                problems.append("%s line %d names the sound setting %s outside %s's key table; a name the "
                                "parser's table does not hold is not passed" % (path, n, lit, INI_PARSER))
    if prefix_defs != 1:
        problems.append("%s: the section's prefix %s must be defined once, in RDCU_INI_SECTION (%d found)"
                        % (INI_DEFS, INI_PREFIX, prefix_defs))
    return out


# The text editor takes a TEXT pointer before the section. Profile APIs
# start with the section. A deletion can also erase a preserved override.
INSTALLER_WRITE_OFFSET = {
    "ini_set": 1, "ini_del": 1, "ini_del_sec": 1,
    "WriteProfileString": 0, "WritePrivateProfileString": 0,
}
C_QUOTED = LIT1 + r"|'(?:[^'\\\n]|\\.)*'"
INSTALLER_WRITE = re.compile(
    C_QUOTED + r"|\b(" + "|".join(INSTALLER_WRITE_OFFSET) + r")\s*\(")
C_ARGUMENT_TOKEN = re.compile(C_QUOTED + r"|[][(){},]")


def c_call_args(text, start):
    """Split arguments at top-level commas, keeping their source text."""
    args = []
    positions = []
    depth = 0
    for token in C_ARGUMENT_TOKEN.finditer(text, start):
        ch = token[0]
        if depth == 0 and ch in (",", ")"):
            arg = text[start:token.start()]
            args.append(arg.strip())
            positions.append(start + len(arg) - len(arg.lstrip()))
            if ch == ")":
                return args, positions, token.end()
            start = token.end()
        elif ch in ("(", "[", "{"):
            depth += 1
        elif ch in (")", "]", "}"):
            depth -= 1
    return [], [], start


INSTALLER_DIRECTIVE = re.compile(r"^[ \t]*#[ \t]*(\w+)([^\n]*)", re.M)


def installer_source(text):
    return c_code(re.sub(r"\\\r?\n", "", text))


def installer_guard(text, directives):
    if len(directives) < 3:
        return None
    first, second, last = directives[0], directives[1], directives[-1]
    guard = first[2].strip()
    if (first[1] != "ifndef" or second[1] != "define" or second[2].strip() != guard
            or last[1] != "endif" or text[:first.start()].strip()
            or text[first.end():second.start()].strip() or text[last.end():].strip()):
        return None
    depth = 1
    for directive in directives[2:-1]:
        cmd = directive[1]
        if cmd in ("if", "ifdef", "ifndef"):
            depth += 1
        elif cmd == "endif":
            depth -= 1
            if not depth:
                return None
        elif depth == 1 and cmd in ("else", "elif"):
            return None
    return guard if depth == 1 else None


INSTALLER_DECL = set(("auto char const double enum extern float int long register restrict short "
                      "signed static struct typedef union unsigned void volatile _Atomic _Bool "
                      "_Complex _Thread_local typeof typeof_unqual __typeof __typeof__ ## %:%:").split())
INSTALLER_MACRO_TOKEN = re.compile(C_QUOTED + r"|(\b[A-Za-z_]\w*\b|##|%:%:)")


# The installer recipes use -I src/installer and Open Watcom's headers.
# The compiler headers used here are outside the repository. Resolve a
# repository header first, since it can shadow a compiler header.
INSTALLER_SYSTEM_HEADERS = set(("conio.h ctype.h dde.h direct.h dos.h errno.h fcntl.h io.h "
                                "process.h signal.h stdarg.h stdio.h stdlib.h string.h sys/stat.h "
                                "sys/types.h time.h unistd.h windows.h").split())


def installer_macros(path, sources, files, defines, active, macro_tokens, limit=None,
                     conditional=False):
    """Apply directives in source order. An unmodelled conditional leaves
    the names it can change unresolved until an unconditional directive."""
    if path in active:
        return False
    active = active | {path}
    text = sources[path]
    directives = list(INSTALLER_DIRECTIVE.finditer(text, 0, limit if limit is not None else len(text)))
    guard = installer_guard(text, directives) if path.endswith(".h") else None
    if guard and guard in defines and defines[guard] is not None:
        return False
    if guard and guard not in defines and not conditional:
        defines[guard] = ""
        directives = directives[2:-1]
    depth = 0
    unresolved = False
    for m in directives:
        cmd, body = m[1], m[2].strip()
        if cmd in ("if", "ifdef", "ifndef"):
            depth += 1
        elif cmd == "endif":
            depth -= 1
        elif cmd == "include":
            quoted = re.fullmatch(r'"([^"]+)"', body)
            angled = re.fullmatch(r"<([^>]+)>", body)
            if not (quoted or angled):
                # An expanded include can supply macros or declarations.
                unresolved = True
                continue
            name = (quoted or angled)[1].replace("\\", "/")
            roots = [posixpath.dirname(path), INSTALLER_DIR] if quoted else [INSTALLER_DIR]
            headers = (posixpath.normpath(posixpath.join(root, name)) for root in roots)
            header = next((h for h in headers if h in files), None)
            if header is not None:
                if header not in sources:
                    sources[header] = installer_source(files[header])
                unresolved |= installer_macros(header, sources, files, defines, active, macro_tokens,
                                               conditional=conditional or depth != 0)
            elif not angled or name not in INSTALLER_SYSTEM_HEADERS:
                unresolved = True
        elif cmd in ("define", "undef"):
            decl = re.fullmatch(r"([A-Za-z_]\w*)(.*)", body)
            if not decl:
                continue
            name, value = decl.groups()
            if cmd == "define":
                replacement = re.sub(r"^\([^)]*\)", "", value)
                macro_tokens.update(m[1] for m in INSTALLER_MACRO_TOKEN.finditer(replacement) if m[1])
            if conditional or depth:
                defines[name] = None
            elif cmd == "undef":
                defines.pop(name, None)
            else:
                defines[name] = c_literal_value(value.strip()) if value.strip() else ""
    return unresolved


def installer_name(path, sources, files, text, arg, pos, name_args):
    value = c_literal_value(arg)
    if value is not None or not re.fullmatch(r"[A-Za-z_]\w*", arg):
        return value
    defines = {}
    macro_tokens = set()
    if installer_macros(path, sources, files, defines, set(), macro_tokens, pos):
        return None
    if arg in defines:
        return defines[arg] if defines[arg] != "" else None
    # The unexpanded text cannot establish a unique binding if a macro can
    # spell its name, introduce a declaration, or paste identifier tokens.
    if arg in macro_tokens or INSTALLER_DECL & macro_tokens:
        return None
    names = [m for m in re.finditer(C_QUOTED + r"|\b(" + arg + r")\b", text) if m[1]]
    bindings = [m for m in names if m.start() not in name_args]
    if len(bindings) == 1:
        binding = bindings[0]
        decl = re.match(r"\s*(\[[^\]]*\])?\s*=\s*((?:\s*%s)+)\s*;" % LIT1,
                        text[binding.end():])
        # A macro can modify writable storage without naming it in this text.
        immutable = r"\b(?:const\s+char|char\s+const)\s*"
        if decl and re.search(immutable + (r"$" if decl[1] else r"\*\s*const\s+$"),
                              text[:binding.start()]):
            # Any other use could declare a shadow or modify the name. The
            # sole declaration must also be visible from this call.
            if binding.start() >= pos:
                return None
            depth = 0
            for token in re.finditer(C_QUOTED + r"|[{}]", text[binding.end() + decl.end():pos]):
                if token[0] == "{":
                    depth += 1
                elif token[0] == "}":
                    depth -= 1
                    if depth < 0:
                        return None
            return c_literal_value(decl[2])
    return None


def installer_writes(files, problems):
    """Find installer profile writes and whether it passes /O switches on."""
    paths = [path for path in sorted(files) if path.startswith(INSTALLER_DIR) and path.endswith((".c", ".h"))]
    sources = {path: installer_source(files[path]) for path in paths}
    wrote = {}
    for path in paths:
        source = sources[path]
        text = INSTALLER_DIRECTIVE.sub(lambda m: " " * len(m[0]), source)
        calls = []
        name_args = set()
        for m in INSTALLER_WRITE.finditer(text):
            api = m[1]
            if api is None:
                continue
            args, positions, end = c_call_args(text, m.end())
            if re.match(r"\s*\{", text[end:]):
                continue  # Function definition.
            offset = INSTALLER_WRITE_OFFSET[api]
            if len(args) <= offset:
                continue
            # Declarations for the editor helpers have a typed first argument.
            if offset and re.fullmatch(r"TEXT\s*\*\s*\w+", args[0]):
                continue
            calls.append((api, offset, args, positions))
            name_args.update(positions[offset:offset + 2])
        for api, offset, args, positions in calls:
            deletes = api in ("ini_del", "ini_del_sec")
            if (api == "WriteProfileString" and [x.strip() for x in args] == ["NULL"] * 3 or
                    api == "WritePrivateProfileString" and [x.strip() for x in args[:3]] == ["NULL"] * 3):
                continue    # Windows' cached INI file written out: no setting is written.
            sec = installer_name(path, sources, files, text, args[offset], positions[offset], name_args)
            if sec is None:
                problems.append("%s: %s names a section the check cannot read: %s"
                                % (path, api, args[offset]))
                continue
            if not deletes:
                sec = sec.partition("]")[0].strip(" \t\r\n\v\f")
            key_arg = args[offset + 1] if len(args) > offset + 1 else ""
            key = (installer_name(path, sources, files, text, key_arg, positions[offset + 1], name_args)
                   if key_arg else None)
            if key is None:
                if sec.lower() == "386enh":
                    problems.append("%s: %s writes to [%s] with a key the check cannot read: %s"
                                    % (path, api, sec, key_arg or "(whole section)"))
                continue
            if deletes:
                if sec.lower() == "386enh" and key.lower() in COMM_OVERRIDE_NAMES:
                    problems.append("the installer deletes preserved hardware override [%s] %s" % (sec, key))
                continue
            key = key.partition("=")[0].strip(" \t\r\n\v\f")
            val = c_literal_value(args[offset + 2]) if len(args) > offset + 2 else None
            wrote.setdefault((sec, key), []).append(val)
    main = files.get(INSTALLER_MAIN)
    passes = main is not None and PASSTHROUGH in main
    return wrote, passes


def list_file(files, path, problems, columns):
    """{name: rest} of a list file: one row a line, the setting first, then
    its source or reason; '#' lines and blank lines are passed."""
    text = files.get(path)
    out = {}
    if text is None:
        problems.append("%s is missing" % path)
        return out
    for n, ln in enumerate(text.split("\n"), 1):
        ln = ln.rstrip("\r")
        if not ln.strip() or ln.lstrip().startswith("#"):
            continue
        m = re.match(r"^(\S+)\s+(\S.*)$", ln)
        if not m:
            problems.append("%s line %d: a row is a setting and its %s: %s" % (path, n, columns, ln))
            continue
        if m.group(1) in out:
            problems.append("%s line %d: %s is listed twice" % (path, n, m.group(1)))
        out[m.group(1)] = m.group(2)
    return out


def not_written(files, problems):
    """{name: reason} of scripts/settings/not-written.txt."""
    return list_file(files, NOT_WRITTEN, problems, "reason")


def host_body(text):
    """The body of OsGetConfig in C text, or None. Braces inside string
    literals and character constants are not counted (comments are blanked
    before this is called)."""
    m = re.search(r"\b(?:ULONG|u32)\s+OsGetConfig\s*\([^)]*\)\s*\{", text)
    if not m:
        return None
    depth = 0
    i = m.end() - 1
    n = len(text)
    while i < n:
        c = text[i]
        if c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                if text[j] == "\\":
                    j += 1
                j += 1
            i = j + 1
            continue
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return text[m.end():i]
        i += 1
    return None


def serial_rx_answers(body, test_build):
    """Read direct arms of the contract build's initial name dispatch."""
    body = body.replace("\r\n", "\n")
    # Read both contract builds. Unknown directives cannot establish a fixed answer.
    body = re.sub(r"^[ \t]*#(ifdef|ifndef) RDCU_TEST_BUILD[ \t]*\n([^#]*?)^[ \t]*#endif[ \t]*$",
                  lambda m: m[2] if (m[1] == "ifdef") == test_build else "", body, flags=re.M)
    body = re.sub(r"^[ \t]*#ifdef RDCU_ON_CONTRACT[ \t]*\n([^#]*?)^[ \t]*#endif[ \t]*$",
                  r"\1", body, flags=re.M)
    decls = re.match(r"(?:\s*(?:ULONG|u32)\s+\w+(?:\s*=\s*Default)?\s*;)*", body)
    pos = decls.end()
    branch = r"\s*if\s*\("
    answers = {}
    while True:
        start = re.match(branch, body[pos:])
        if not start:
            break
        args, _, end = c_call_args(body, pos + start.end())
        assignment = re.match(r"\s*v\s*=\s*([^;{}#]+);", body[end:]) if end else None
        if not assignment:
            break
        # Only a literal name comparison, optionally guarded by a flag,
        # proves that an earlier arm cannot answer a different setting.
        condition = re.fullmatch(
            r'(\(\s*\w+\s*&\s*\w+\s*\)\s*&&\s*)?'
            r'same\s*\(\s*Name\s*,\s*"([A-Za-z0-9]+)"\s*\)', args[0]
        ) if len(args) == 1 else None
        if not condition:
            return []
        key = condition[2]
        if key in SERIAL_RX:
            value = assignment[1].strip()
            if key in answers or condition[1] or not re.fullmatch(r"0|[1-9][0-9]*", value):
                return []
            answers[key] = int(value)
        pos = end + assignment.end()
        branch = r"\s*else\s+if\s*\("
    # Only the lookup cache and logging may follow the dispatch. An
    # assignment or another return here can change even a literal answer.
    tail = " ".join(re.findall(C_QUOTED + r"|\w+|\+\+|==|\|\||\S", body[pos:]))
    if tail != "return ini_config ( Name , v , Default ) ;" and not re.fullmatch(
            r'for \( i = 0 ; i < nasked ; (?:i \+\+|\+\+ i) \) '
            r'if \( asked \[ i \] == Name \|\| same \( asked \[ i \] , Name \) \) return v ; '
            r'if \( nasked < ARRAY_SIZE \( asked \) \) asked \[ nasked \+\+ \] = Name ; '
            r'(?:rdcu_log \( (?:Name|' + LIT1 + r'|v == Default \? ' + LIT1 + ' : ' + LIT1 + r') \) ; '
            r'|rdcu_logu \( v \) ; )*return v ;',
            tail):
        return []
    return [answers[name] for name in SERIAL_RX if name in answers]


# The only uses of the parameter Name the check recognizes in OsGetConfig.
HOST_FORMS = [
    r"\bsame\s*\(\s*asked\s*\[\s*i\s*\]\s*,\s*Name\s*\)",
    r"\basked\s*\[\s*i\s*\]\s*==\s*Name\b",
    r"\basked\s*\[\s*nasked\s*\+\+\s*\]\s*=\s*Name\b",
    r"\brdcu_log\s*\(\s*Name\s*\)",
    r"\breturn\s+ini_config\s*\(\s*Name\s*,\s*v\s*,\s*Default\s*\)\s*;",
]


def host_names(files, problems):
    """The names the core asks the DOS host for, and those the host answers
    (OsGetConfig, src/dos/rdcuos.c). The host has no setting store: it
    answers each name itself, from a fixed value or from a switch. This
    also checks the xHCI timeout override in the contract table. Every
    use of the parameter Name in the function must be one of the forms the
    check recognizes."""
    names = set()
    literal = r'"((?:[^"\\\n]|\\.)*)"'
    defined = False
    for path in sorted(files):
        if path.startswith(INSTALLER_DIR) or not path.startswith("src/") or not path.endswith((".c", ".h")):
            continue
        text = c_code(files[path])
        for m in re.finditer(r"\bOsGetConfig\s*\(", text):
            tail = text[m.end():]
            lit = re.match(r"\s*%s" % literal, tail)
            if lit:
                names.add(lit.group(1))
            elif re.match(r"\s*const\s+char\b", tail) and re.search(r"\b(ULONG|u32|int|void)\s+$", text[:m.start()]):
                if path != HOST_FILE:
                    problems.append("%s: OsGetConfig defined outside %s; the check reads its answers there only" % (path, HOST_FILE))
            else:
                problems.append("%s: a call of OsGetConfig whose name is not a literal; a name the check cannot read is not passed" % path)
        if path == HOST_FILE:
            body = host_body(text)
            if body is None:
                problems.append("%s: the function OsGetConfig is not found; the names it answers cannot be taken" % path)
                continue
            defined = True
            for m in re.finditer(r"\bsame\s*\(\s*Name\s*,\s*%s\s*\)" % literal, body):
                names.add(m.group(1))
            rest = re.sub(r"\bsame\s*\(\s*Name\s*,\s*%s\s*\)" % literal, " ", body)
            for f in HOST_FORMS:
                rest = re.sub(f, " ", rest)
            for m in re.finditer(r"\bName\b", rest):
                line = rest[:m.start()].count("\n") + 1
                problems.append("%s: OsGetConfig uses Name in a form the check does not recognize (line %d of the function); "
                                "every comparison must be same(Name, \"literal\")" % (path, line))
    contract = c_code(files.get("src/dos/rdcusvc.c", ""))
    if re.search(r"\bt\s*\[\s*RDCU_SET_XHCI_COMMAND_TIMEOUT_MS\s*\]\s*\.State\s*=\s*RDCU_SET_FOUND\b", contract):
        names.add("RdcUsbXhciCommandTimeout")
    if not defined and HOST_FILE in files:
        problems.append("%s: no definition of OsGetConfig found" % HOST_FILE)
    return names


def doc_rows(files):
    """Every table row of docs/using/*.md as (path, first-cell code spans,
    the rest of the row)."""
    rows = []
    for path in sorted(files):
        if not (path.startswith("docs/using/") and path.endswith(".md")):
            continue
        for ln in files[path].split("\n"):
            ln = ln.rstrip("\r")
            if not ln.startswith("|"):
                continue
            cells = [c.strip() for c in ln.strip().strip("|").split("|")]
            if len(cells) < 2 or set(cells[0]) <= set("-: "):
                continue
            rows.append((path, re.findall(r"`([^`]+)`", cells[0]), cells[1:], ln))
    return rows


def check_uas_settings(source, rows, problems):
    table = re.search(r"\buasSettings\s*\[[^\]]*\]\s*=\s*\{(.*?)\};",
                      c_code(source), re.S)
    if not table:
        problems.append("%s: the UAS settings table is missing" % UAS_ENGINE)
        return
    for entry in re.finditer(r'"(RdcUsb\w+)"\s*,\s*([^,}]+)', table[1]):
        name, default = entry[1], entry[2].strip()
        # MaxPieceKB is read by the Windows front end, which DOS excludes.
        if name == "RdcUsbUasMaxPieceKB":
            continue
        matches = [cells for path, _, cells, line in rows
                   if path in (DOS_INI_DOC, SWITCH_DOC) and line.split("|")[1].strip("` ") == name]
        if not matches:
            problems.append("%s: %s needs a fixed DOS setting row" % (SWITCH_DOC, name))
        elif len(matches) != 1 or matches[0][0].strip("`") != default:
            problems.append("%s: %s must have one row with DOS value %s"
                            % (SWITCH_DOC, name, default))


def check_dos_ini_docs(files, rows, problems):
    if DOS_INI_KEYS not in files:
        return {}
    active = set(re.findall(r'X\("(RdcUsb\w+)"', files.get("src/dos/rdcuikey.h", "")))
    keys = set()
    for line in files[DOS_INI_KEYS].splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        parts = line.split("|")
        if len(parts) != 12:
            problems.append("%s: malformed key row" % DOS_INI_KEYS)
            continue
        flags = parts[9].strip().split(",")
        name = parts[0].strip()
        if "answered" not in flags and ("pending" not in flags or name in active):
            keys.add(name)
    documented = {}
    for path, spans, cells, _ in rows:
        if path != DOS_INI_DOC or not spans:
            continue
        name = spans[0]
        if name in documented or len(cells) != 4 or not all(cells):
            problems.append("%s: duplicate or incomplete row for %s" % (path, name))
        documented[name] = cells[0] if cells else ""
    for name in sorted(keys - documented.keys()):
        problems.append("%s does not document the DOS INI key %s" % (DOS_INI_DOC, name))
    for name in sorted(documented.keys() - keys):
        problems.append("%s documents %s, which is not a DOS INI key" % (DOS_INI_DOC, name))
    if "`[RdcUsb]`" not in files.get(DOS_INI_DOC, ""):
        problems.append("%s does not name the section [RdcUsb] in a code span" % DOS_INI_DOC)
    return documented


def check_tree(files):
    problems = []
    switches = switches_of(files, problems)
    keys = keys_read(files, problems)
    wrote, passes = installer_writes(files, problems)
    listed = not_written(files, problems)
    answered = list_file(files, HOST_ANSWERED, problems, "source")
    host = host_names(files, problems)
    rows = doc_rows(files)
    dos_ini = check_dos_ini_docs(files, rows, problems)
    if UAS_ENGINE in files:
        check_uas_settings(files[UAS_ENGINE], rows, problems)

    # documented: switches
    doc_sw = {}
    for path, spans, rest, ln in rows:
        if path == SWITCH_DOC and spans and spans[0].startswith("/"):
            base = spans[0].lstrip("/").split(":")[0].upper()
            if base in doc_sw:
                problems.append("%s: /%s has two rows" % (path, base))
            doc_sw[base] = (spans[0], " ".join(rest), ln)
    for name in sorted(switches):
        base = name.lstrip("/").split(":")[0].upper()
        if base not in doc_sw:
            problems.append("the DOS driver reads %s and docs/using does not document it (a table row of %s)" % (name, SWITCH_DOC))
            continue
        span, text, ln = doc_sw[base]
        want_num = name.endswith(":n")
        if want_num and not span.upper().endswith(":N"):
            problems.append("%s reads %s, which takes a number, and its row names it `%s`" % (name, name, span))
        if ":" in name and not want_num:
            if "`%s`" % name not in ln and "`%s`" % name.upper() not in ln.upper():
                problems.append("the DOS driver reads the variant %s and its row does not name it in a code span" % name)
        if not text.strip():
            problems.append("the row of %s says nothing" % name)
    read_bases = set(n.lstrip("/").split(":")[0].upper() for n in switches)
    for base in sorted(doc_sw):
        # The INIT lane adds /NOINI to the parser. The documented switch
        # can arrive with its file format, before that parser change.
        if base not in read_bases and not (base == "NOINI" and DOS_INI_KEYS in files):
            problems.append("%s documents the switch %s, which no driver reads" % (SWITCH_DOC, doc_sw[base][0]))

    # documented: keys
    doc_key = {}
    for path, spans, rest, ln in rows:
        if spans and ((path == KEY_DOC and spans[0].startswith("RdcUsb"))
                      or (path == COMM_DOC and spans[0] in COMM_KEYS)):
            if (path, spans[0]) in doc_key:
                problems.append("%s: %s has two rows" % (path, spans[0]))
            doc_key[path, spans[0]] = rest
    documented_keys = set()
    for (sec, key), default in sorted(keys.items()):
        path = COMM_DOC if sec == "386Enh" and key in COMM_KEYS else KEY_DOC
        documented_keys.add((path, key))
        if (path, key) not in doc_key:
            problems.append("a driver reads [%s] %s and docs/using does not document it (a table row of %s)" % (sec, key, path))
            continue
        if "`[%s]`" % sec not in files.get(path, ""):
            problems.append("%s does not name the section [%s] in a code span" % (path, sec))
        cells = doc_key[path, key]
        if default is not None:
            dflt = cells[0].strip() if cells else ""
            if len(dflt) >= 2 and dflt.startswith("`") and dflt.endswith("`"):
                dflt = dflt[1:-1]
            if dflt != default[1]:
                problems.append("%s: the default of %s is %s, and the call gives %s" % (path, key, dflt or "(none)", default[1]))
        if len(cells) < 2 or not cells[1].strip():
            problems.append("the row of %s says nothing" % key)
    for path, key in sorted(doc_key.keys() - documented_keys):
        problems.append("%s documents %s, which no driver reads" % (path, key))
    # documented: the keys a program writes (design record 0024, question 652)
    # A program's own document, where it has one, holds its row: a key that another program
    # reads has a row of its own in KEY_DOC, which must not stand in for the writer's.
    for (sec, key), path in sorted(keys_written(files, problems).items()):
        own = WRITER_DOC.get(path)
        docs = [p for p, spans, rest, ln in rows if spans and spans[0] == key and rest and rest[-1].strip()
                and (own is None or p == own)]
        if not docs:
            problems.append("%s writes [%s] %s and %s does not document it (a table row whose first cell is the key)"
                            % (path, sec, key, own or "docs/using"))
        elif not any("`[%s]`" % sec in files.get(p, "") for p in docs):
            problems.append("%s documents %s and does not name the section [%s] in a code span" % (docs[0], key, sec))

    # the sound settings file's keys (design record 0035, section 5): each in
    # docs/using/dos-sound.md, the section named there in a code span, and each
    # listed as the programs' rather than the installer's
    ini = ini_keys(files, problems)
    doc_ini = {}
    for path, spans, rest, ln in rows:
        if path == SOUND_DOC and spans and spans[0].startswith("RdcUsbMixer"):
            if spans[0] in doc_ini:
                problems.append("%s: %s has two rows" % (path, spans[0]))
            doc_ini[spans[0]] = rest
    sdoc = files.get(SOUND_DOC, "")
    for name in ini:
        if name not in doc_ini:
            problems.append("the sound settings parser reads %s and docs/using does not document it (a table "
                            "row of %s)" % (name, SOUND_DOC))
            continue
        if not doc_ini[name] or len(doc_ini[name]) < 2 or not doc_ini[name][1].strip():
            problems.append("the row of %s says nothing" % name)
    for name in sorted(doc_ini):
        if name not in ini:
            problems.append("%s documents the sound setting %s, which no parser reads" % (SOUND_DOC, name))
    if SINI_DEFS in files:
        defs = c_code(files[SINI_DEFS])
        for name, value in sorted(SINI_DEFINES.items()):
            if re.findall(r'#define\s+%s\s+"([^"]*)"' % name, defs) != [value]:
                problems.append("%s must define %s once, as \"%s\"" % (SINI_DEFS, name, value))
        if "`[rdcusnd.drv]`" not in sdoc:
            problems.append("%s does not name the section [rdcusnd.drv] in a code span" % SOUND_DOC)
    if ini and "`[RdcUsbMixer." not in sdoc:
        problems.append("%s does not name the section [RdcUsbMixer.XXXXXXXX] in a code span" % SOUND_DOC)
    for name in ini:
        if name not in listed:
            problems.append("the sound settings file's key %s is written by the programs, not the installer, and "
                            "%s does not list it" % (name, NOT_WRITTEN))
    for (sec, key), vals in sorted(wrote.items()):
        if sec.startswith("RdcUsbMixer"):
            problems.append("the installer writes [%s] %s; the sound settings file is written by the programs"
                            % (sec, key))

    # Reject writes independently of reader coverage and of the value written.
    for sec, key in sorted(wrote):
        if sec.lower() == "386enh" and key.lower() in COMM_OVERRIDE_NAMES:
            problems.append("the installer writes preserved hardware override [%s] %s" % (sec, key))

    # written by the installer
    for (sec, key), default in sorted(keys.items()):
        vals = wrote.get((sec, key))
        if vals is None:
            if key not in listed:
                problems.append("a driver reads %s and the installer does not write it, and %s does not list it with its reason" % (key, NOT_WRITTEN))
            continue
        if sec == "386Enh" and key in COMM_KEYS:
            continue
        if any(v is None for v in vals):
            if key not in listed:
                problems.append("the installer writes %s with a value that is not a literal, which the check cannot compare with the "
                                "driver's default; write a literal, or list it in %s with the reason" % (key, NOT_WRITTEN))
        elif key in listed:
            problems.append("%s lists %s, which the installer writes" % (NOT_WRITTEN, key))
        for v in vals:
            if v is None:
                continue
            same = v == default[1]
            if default[0] == "int":
                same = bool(re.match(r"^-?\d+$", v)) and int(v) == int(default[1])
            if not same:
                problems.append("the installer writes %s as %s, and the driver's default is %s" % (key, v, default[1]))
    for name in sorted(switches):
        if name not in listed and not (name == "/NOINI" and DOS_INI_KEYS in files):
            problems.append("a driver reads %s; the installer writes switches only as the user gives them after /O, and %s does not list it" % (name, NOT_WRITTEN))
    if switches and not passes:
        problems.append("%s: the installer's usage does not show the pass-through '%s' that writes the driver's switches" % (INSTALLER_MAIN, PASSTHROUGH))
    # the names the core asks the host for: each listed with where its value comes from
    for name in sorted(host):
        if name not in answered:
            problems.append("the DOS host answers the core's setting %s and %s does not list it" % (name, HOST_ANSWERED))
    for name in sorted(answered):
        if name not in host:
            problems.append("%s lists %s, which the DOS host does not answer" % (HOST_ANSWERED, name))
            continue
        src = answered[name].split()[0]
        if name in SERIAL_RX:
            if src != "fixed":
                problems.append("%s: %s must be answered from fixed, not %s" % (HOST_ANSWERED, name, src))
            if not dos_ini and not any(
                    path == SWITCH_DOC and name in names and
                    any(cell.lower().startswith("set by the driver") for cell in cells)
                    for path, names, cells, _ in rows):
                problems.append("%s: %s must have a table row marked set by the driver" % (SWITCH_DOC, name))
        elif src.startswith("/"):
            if src not in switches:
                problems.append("%s: %s is answered from %s, which no driver reads" % (HOST_ANSWERED, name, src))
        elif src not in ("fixed", "test"):
            problems.append("%s: the source of %s is fixed, test or a switch, not '%s'" % (HOST_ANSWERED, name, src))
    if (re.search(r"\bsrc/class/serial\b", files.get(CLASS_PIN, ""))
            or any(name in host for name in SERIAL_RX)):
        body = host_body(c_code(files.get(HOST_FILE, ""))) or ""
        values = [serial_rx_answers(body, test) for test in (False, True)]
        documented = []
        for path, names, cells, _ in rows:
            if path != SWITCH_DOC or not set(SERIAL_RX).issubset(names):
                continue
            for cell in cells:
                value = re.fullmatch(r"Set by the driver to (two|[0-9]+) receive transfers of "
                                     r"([0-9]+(?:,[0-9]{3})*) bytes each per USB serial port", cell)
                if value:
                    count = 2 if value[1] == "two" else int(value[1])
                    documented.append([count, int(value[2].replace(",", ""))])
        if dos_ini:
            defaults = [dos_ini.get(name) for name in SERIAL_RX]
            documented = [[int(d) for d in defaults]] if all(d and d.isdigit() for d in defaults) else []
        if any(len(v) != len(SERIAL_RX) or documented != [v] for v in values):
            problems.append("%s: serial receive values must match OsGetConfig" % SWITCH_DOC)
        elif any(not 1 <= count <= 16 or not 64 <= size <= 16384 or size % 1024
                 for count, size in values):
            # The adapter's RdcuClConfigGet substitutes the pinned serial
            # table's defaults outside its limits (rdcusrcl.c, rdcusrpt.h).
            # UcPortCreate also rounds to whole bulk packets, up to 1,024 bytes.
            problems.append("%s: serial receive values must reach the class core unchanged" % SWITCH_DOC)
    known = set(switches) | {key for _, key in keys} | set(ini)
    for name in sorted(listed):
        if name not in known:
            problems.append("%s lists %s, which no driver reads" % (NOT_WRITTEN, name))
    return problems


# ---- the cases: a small tree in memory that passes, and one planted change
# each, with the problem it must raise.

GOOD = {
    "src/dos/rdcudos.asm": (
        "parse_cmdline:\n"
        "        les si, [cmdline]\n"
        "        ; switch: /SPEED:n\n"
        "        ; switch: /NORTCCHK\n"
        "        ; switch: /Q\n"
        ".tk:    cmp al, ' '\n"
        "        cmp di, 80\n"
        "        cmp ax, 1000\n"
        "        or ax, 2020h\n"
        "        cmp al, '/'\n"
        "        cmp al, 'a'\n"
        "        cmp al, 'z'\n"
        "        cmp dword [tok], 'SPEE'         ; the speed\n"
        "        cmp word [tok+4], 'D:'\n"
        "        cmp dword [tok], 'NORT'\n"
        "        cmp dword [tok+4], 'CCHK'\n"
        "        cmp word [tok], 'Q'\n"
        "        mov bx, optab\n"
        "        ret\n"
        "tok     times 32 db 0\n"
        "optab:\n"
        "        dd OPT_NOHID\n"
        "        db 'NOHID', 0\n"
        "        dd OPT_COM1\n"
        "        db 'COM1', 0\n"
        "        dd 0\n"
        "cmdline         dd 0\n"
        "        mov [cmdline], eax\n"
    ),
    "src/dos/rdcuinit.inc": (
        "rdcu_switches:\n"
        "        ; switch: /R:n\n"
        "        ; switch: /RTC\n"
        "        ; switch: /RTC:C\n"
        "        les si, [cmdline]\n"
        "        cmp al, 'r'\n"
        "        cmp ax, 'tc'\n"
        "        cmp ax, ':c'\n"
        "        cmp byte [es:si+1], ':'\n"
        "        ret\n"
        "rdcu_other:\n"
    ),
    "src/wintools/rdcuwhl.c": (
        "static const char def[] = \"a,\" \"b\";\n"
        "int f(void) {\n"
        "    /* a comment naming \"RdcUsbGone\" is no setting */\n"
        "    a = GetProfileInt(\"RdcUsbWheel\", \"RdcUsbWheelLines\", 3);\n"
        "    b = GetProfileInt(\"RdcUsbWheel\", \"RdcUsbXButtons\", 1);\n"
        "    GetProfileString(\"RdcUsbWheel\", \"RdcUsbNoAutoScroll\", def, buf, 9);\n"
        "    set_speed(GetProfileInt(\"RdcUsbWheel\", \"RdcUsbMouseSpeed\", 0));\n"
        "}\n"
    ),
    "src/wintools/rdcutree.c": (
        "void s(void) {\n"
        "    WriteProfileString(\"RdcUsbWheel\", \"RdcUsbMouseSpeed\", t);\n"
        "}\n"
    ),
    "src/common/rdcuini.h": (
        "/* the section's first characters */\n"
        "#define RDCU_INI_SECTION    \"RdcUsbMixer.\"\n"
    ),
    "src/common/rdcuini.c": (
        "static const struct ini_key {\n"
        "    const char *name;\n"
        "    unsigned char id;\n"
        "} rdcu_ini_keys[2] = {\n"
        "    { \"RdcUsbMixerMaster\", 0 },\n"
        "    { \"RdcUsbMixerMute\", 1 }\n"
        "};\n"
    ),
    SOUND_DOC: (
        "In `RDCUSND.VOL`, a section for each device, `[RdcUsbMixer.XXXXXXXX]`:\n"
        "\n"
        "| Key | Default | What it does |\n"
        "|---|---|---|\n"
        "| `RdcUsbMixerMaster` | 0 | The master volume |\n"
        "| `RdcUsbMixerMute` | 0 | 1 mutes the device |\n"
    ),
    "docs/using/usb-tree.md": (
        "In `WIN.INI`, section `[RdcUsbWheel]`:\n"
        "\n"
        "| Key | What writes it |\n"
        "|---|---|\n"
        "| `RdcUsbMouseSpeed` | The Mouse speed dialog |\n"
    ),
    "src/installer/rdcuedit.h": "#define OWNSEC \"RdcUsb\"\n#define WHEELSEC \"RdcUsbWheel\"\n",
    "src/installer/rdcuedit.c": (
        '#include "rdcuedit.h"\n'
        "int g(void) {\n"
        "    ini_set(t, OWNSEC, \"RdcUsbOldMouse\", cur);\n"
        "    ini_set(t, WHEELSEC, \"RdcUsbWheelLines\", \"3\");\n"
        "    ini_set(t, WHEELSEC, \"RdcUsbNoAutoScroll\", \"a,b\");\n"
        "}\n"
    ),
    "src/installer/rdcusetu.c": "printf(\"Usage: X [/O switches...]\\n\");\n",
    CLASS_PIN: "# src/basic/storage and src/class/serial\n",
    "src/dos/rdcuos.c": (
        "ULONG OsGetConfig(const char *Name, ULONG Default)\n"
        "{\n"
        "    if (same(Name, \"RdcUsbUseInterrupts\")) v = 0;\n"
        "    else if ((o & 1) && same(Name, \"RdcUsbDebugLevel\")) v = 2;\n"
        "#ifdef RDCU_ON_CONTRACT\n"
        "    else if (same(Name, \"RdcUsbSerialRxTransfers\")) v = 2;\n"
        "    else if (same(Name, \"RdcUsbSerialRxSize\")) v = 1024;\n"
        "#endif\n"
        "    for (i = 0; i < nasked; i++)\n"
        "        if (asked[i] == Name || same(asked[i], Name)) return v;\n"
        "    if (nasked < ARRAY_SIZE(asked)) asked[nasked++] = Name;\n"
        "    rdcu_log(Name);\n"
        "    return v;\n"
        "}\n"
    ),
    "src/dos/rdcuusb.c": "int h(void) { return OsGetConfig(\"RdcUsbUseInterrupts\", 0); }\n",
    "scripts/settings/host-answered.txt": (
        "# name, source\n"
        "RdcUsbUseInterrupts fixed polling only\n"
        "RdcUsbDebugLevel /Q the log's level\n"
        "RdcUsbSerialRxTransfers fixed two transfers\n"
        "RdcUsbSerialRxSize fixed 1024 bytes\n"
    ),
    "scripts/settings/not-written.txt": (
        "# setting, reason\n"
        "/SPEED:n the user's, after /O\n"
        "/NORTCCHK the user's, after /O\n"
        "/Q the user's, after /O\n"
        "/NOHID the user's, after /O\n"
        "/COM1 the user's, after /O\n"
        "/R:n the user's, after /O\n"
        "/RTC the user's, after /O\n"
        "/RTC:C the user's, after /O\n"
        "RdcUsbXButtons default taken when absent\n"
        "RdcUsbMouseSpeed the USB Tree writes it; none taken when absent\n"
        "RdcUsbMixerMaster written by the sound test and mixer programs\n"
        "RdcUsbMixerMute written by the sound test and mixer programs\n"
        "COM1Base keeps the hardware override\n"
        "COM1Irq keeps the hardware override\n"
    ),
    SWITCH_DOC: (
        "| Switch | What it does |\n"
        "|---|---|\n"
        "| `/R:n` | Reserves drive letters |\n"
        "| `/SPEED:n` | The pointer speed |\n"
        "| `/NOHID` | No hid |\n"
        "| `/Q` | Quiet |\n"
        "| `/COM1` | Log to COM1 |\n"
        "| `/RTC` | Faster poll; `/RTC:C` is the other way |\n"
        "| `/NORTCCHK` | No check |\n"
        "| `RdcUsbSerialRxTransfers`, `RdcUsbSerialRxSize` | Set by the driver to two receive transfers of 1,024 bytes each per USB serial port |\n"
    ),
    COMM_PROFILE: (
        'int f(void) {\n'
        '    char buf[6];\n'
        '    GetPrivateProfileString("386Enh", "COM1Base", "", buf, 6, "SYSTEM.INI");\n'
        '    int irq = GetPrivateProfileInt("386Enh", "COM1Irq", -1, "SYSTEM.INI");\n'
        '    return irq == -1 ? GetPrivateProfileInt("386Enh", "COM1Irq", 0, "SYSTEM.INI") : irq;\n'
        '}\n'
    ),
    COMM_DOC: (
        "In `SYSTEM.INI`, section `[386Enh]`:\n"
        "| Key | Profile default | What it does |\n"
        "|---|---|---|\n"
        "| `COM1Base` | | Base |\n"
        "| `COM1Irq` | -1 / 0 | Interrupt |\n"
    ),
    KEY_DOC: (
        "In `WIN.INI`, section `[RdcUsbWheel]`:\n"
        "\n"
        "| Key | Default | What it does |\n"
        "|---|---|---|\n"
        "| `RdcUsbWheelLines` | 3 | Lines |\n"
        "| `RdcUsbXButtons` | 1 | Buttons |\n"
        "| `RdcUsbNoAutoScroll` | `a,b` | Classes |\n"
        "| `RdcUsbMouseSpeed` | 0 | The speed sent at the start |\n"
    ),
}


FROB = int.from_bytes(b"FROB", "little")


def PL(line):
    """The good tree with one line added to the first parser."""
    return mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        " + line + "\n"))


def mutate(*edits, **kw):
    files = dict(GOOD)
    for path, old, new in edits:
        if path not in files or old not in files[path]:
            raise AssertionError("self-test case is stale: %r not in %s" % (old, path))
        files[path] = files[path].replace(old, new, 1)
    for path in kw.get("drop", ()):
        del files[path]
    for path, text in kw.get("add", ()):
        files[path] = text
    return files


CASES = [
    ("a complete tree", GOOD, None),
    ("Windows' own system sound entry read",
     mutate(add=[("src/sound/rdcubeep.c",
                  "int f(void) { GetProfileString(\"sounds\", k, \"\", v, 16); return 0; }\n")]),
     None),
    ("the mixer's SYSTEM.INI section under another name",
     mutate(add=[("src/sound/rdcusini.h", '#define SINI_SECTION "boot"\n#define SINI_FILE "system.ini"\n'
                  '#define SINI_PREFIX "RdcUsbMixer."\n')]),
     "must define SINI_SECTION once"),
    ("the mixer's SYSTEM.INI calls in another program",
     mutate(add=[("src/sound/rdcubeep.c", "int f(const char *key, char *v) { "
                  "GetPrivateProfileString(SINI_SECTION, key, \"\", v, 16, SINI_FILE); return 0; }\n")]),
     "are not literals the check can read"),
    ("a switch of optab not documented",
     mutate(("src/dos/rdcudos.asm", "        db 'COM1', 0\n", "        db 'COM1', 0\n        dd OPT_X\n        db 'NEWSW', 0\n")),
     "reads /NEWSW and docs/using does not document it"),
    ("a switch documented that no driver reads",
     mutate((SWITCH_DOC, "| `/Q` | Quiet |\n", "| `/Q` | Quiet |\n| `/GONE` | Not read |\n")),
     "documents the switch /GONE, which no driver reads"),
    ("a switch compared by code and not declared",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp dword [tok], 'FROB'\n")),
     "compared by code that no line '; switch:' declares: 'FROB'"),
    ("a switch declared and not documented",
     mutate(("src/dos/rdcuinit.inc", "        ; switch: /RTC:C\n", "        ; switch: /RTC:C\n        ; switch: /POOL:n\n"),
            ("src/dos/rdcuinit.inc", "        cmp al, 'r'\n", "        cmp al, 'r'\n        cmp eax, 'pool'\n")),
     "reads /POOL:n and docs/using does not document it"),
    ("a declared switch no comparison reads",
     mutate(("src/dos/rdcuinit.inc", "        ; switch: /RTC:C\n", "        ; switch: /RTC:C\n        ; switch: /MIX\n")),
     "/MIX is declared as read"),
    ("a variant not named in its row",
     mutate((SWITCH_DOC, "; `/RTC:C` is the other way", "")),
     "variant /RTC:C"),
    ("a number switch whose row names no number",
     mutate((SWITCH_DOC, "| `/SPEED:n` |", "| `/SPEED` |")),
     "takes a number"),
    ("the command line read in a third place",
     mutate(add=[("src/dos/rdcuwin.inc", "x:\n        les si, [cmdline]\n")]),
     "reads the command line outside the two parsers"),
    ("a parser routine missing",
     mutate(("src/dos/rdcuinit.inc", "rdcu_switches:", "rdcu_switchez:")),
     "the routine rdcu_switches is not found"),
    ("a parser file missing",
     mutate(drop=["src/dos/rdcuinit.inc"]),
     "parser files are missing"),
    ("a key read and not documented",
     mutate(("src/wintools/rdcuwhl.c", "    b = ", "    c = GetProfileInt(\"RdcUsbWheel\", \"RdcUsbNew\", 1);\n    b = ")),
     "reads [RdcUsbWheel] RdcUsbNew and docs/using does not document it"),
    ("a key documented that no driver reads",
     mutate((KEY_DOC, "| `RdcUsbXButtons` | 1 | Buttons |\n", "| `RdcUsbXButtons` | 1 | Buttons |\n| `RdcUsbGhost` | 0 | None |\n")),
     "documents RdcUsbGhost, which no driver reads"),
    ("a default that differs from the document's",
     mutate((KEY_DOC, "| `RdcUsbXButtons` | 1 |", "| `RdcUsbXButtons` | 0 |")),
     "the default of RdcUsbXButtons is 0, and the call gives 1"),
    ("a key whose section the document does not name",
     mutate((KEY_DOC, "`[RdcUsbWheel]`", "RdcUsbWheel")),
     "does not name the section [RdcUsbWheel]"),
    ("a key a program writes whose own document does not have its row, another document having the row of the program that reads it",
     mutate(("docs/using/usb-tree.md", "| `RdcUsbMouseSpeed` | The Mouse speed dialog |\n", "")),
     "writes [RdcUsbWheel] RdcUsbMouseSpeed and docs/using/usb-tree.md does not document it"),
    ("a key a program writes, its own document without it and no other document having it",
     mutate(("docs/using/usb-tree.md", "| `RdcUsbMouseSpeed` | The Mouse speed dialog |\n", ""),
            (KEY_DOC, "| `RdcUsbMouseSpeed` | 0 | The speed sent at the start |\n", ""),
            ("src/wintools/rdcuwhl.c", "    set_speed(GetProfileInt(\"RdcUsbWheel\", \"RdcUsbMouseSpeed\", 0));\n", ""),
            ("scripts/settings/not-written.txt", "RdcUsbMouseSpeed the USB Tree writes it; none taken when absent\n", "")),
     "writes [RdcUsbWheel] RdcUsbMouseSpeed and docs/using/usb-tree.md does not document it"),
    ("a key a program writes and the wheel helper reads, its reader's row missing",
     mutate((KEY_DOC, "| `RdcUsbMouseSpeed` | 0 | The speed sent at the start |\n", "")),
     "reads [RdcUsbWheel] RdcUsbMouseSpeed and docs/using does not document it"),
    ("a key a program writes and the wheel helper reads, its default differing from the document's",
     mutate((KEY_DOC, "| `RdcUsbMouseSpeed` | 0 |", "| `RdcUsbMouseSpeed` | 100 |")),
     "the default of RdcUsbMouseSpeed is 100, and the call gives 0"),
    ("a key a program writes and the wheel helper reads, neither written by the installer nor listed",
     mutate(("scripts/settings/not-written.txt", "RdcUsbMouseSpeed the USB Tree writes it; none taken when absent\n", "")),
     "the installer does not write it"),
    ("a key a program writes whose section its document does not name",
     mutate(("docs/using/usb-tree.md", "`[RdcUsbWheel]`", "RdcUsbWheel")),
     "documents RdcUsbMouseSpeed and does not name the section [RdcUsbWheel]"),
    ("a write whose key is not a literal",
     mutate(("src/wintools/rdcutree.c", "\"RdcUsbMouseSpeed\", t", "k, t")),
     "a call of WriteProfileString whose section, key and default are not literals"),
    ("a write of a setting not named RdcUsb",
     mutate(("src/wintools/rdcutree.c", "\"RdcUsbMouseSpeed\"", "\"MouseSpeed\"")),
     "a profile setting not named RdcUsb...: [RdcUsbWheel] MouseSpeed"),
    ("a key neither written nor listed",
     mutate(("scripts/settings/not-written.txt", "RdcUsbXButtons default taken when absent\n", "")),
     "the installer does not write it, and scripts/settings/not-written.txt does not list it"),
    ("a switch neither listed nor written",
     mutate(("scripts/settings/not-written.txt", "/NOHID the user's, after /O\n", "")),
     "a driver reads /NOHID"),
    ("a listed setting the installer writes",
     mutate(("scripts/settings/not-written.txt", "RdcUsbXButtons", "RdcUsbWheelLines why\nRdcUsbXButtons")),
     "lists RdcUsbWheelLines, which the installer writes"),
    ("a listed setting no driver reads",
     mutate(("scripts/settings/not-written.txt", "/Q the", "/ZZ the user's\n/Q the")),
     "lists /ZZ, which no driver reads"),
    ("a list row with no reason",
     mutate(("scripts/settings/not-written.txt", "/Q the user's, after /O\n", "/Q\n")),
     "a row is a setting and its reason"),
    ("a setting listed twice",
     mutate(("scripts/settings/not-written.txt", "/Q the", "/Q once\n/Q the")),
     "/Q is listed twice"),
    ("the list file missing",
     mutate(drop=["scripts/settings/not-written.txt"]),
     "scripts/settings/not-written.txt is missing"),
    ("a value the installer writes that is not the default",
     mutate(("src/installer/rdcuedit.c", "\"RdcUsbWheelLines\", \"3\"", "\"RdcUsbWheelLines\", \"4\"")),
     "the installer writes RdcUsbWheelLines as 4, and the driver's default is 3"),
    ("an installer with no pass-through",
     mutate(("src/installer/rdcusetu.c", "[/O switches...]", "")),
     "pass-through"),
    ("a profile call with a key that is not a literal",
     mutate(("src/wintools/rdcuwhl.c", "    b = ", "    d = GetProfileInt(\"RdcUsbWheel\", k, 1);\n    b = ")),
     "whose section, key and default are not literals"),
    ("a key not named RdcUsb",
     mutate(("src/wintools/rdcuwhl.c", "    b = ", "    d = GetProfileInt(\"RdcUsbWheel\", \"Other\", 1);\n    b = ")),
     "a profile setting not named RdcUsb"),
    ("a core setting the host answers and the list lacks",
     mutate(("src/dos/rdcuos.c", "    return v;", "    else if (same(Name, \"RdcUsbNewOne\")) v = 1;\n    return v;")),
     "answers the core's setting RdcUsbNewOne and scripts/settings/host-answered.txt does not list it"),
    ("a core setting asked by a call and the list lacks",
     mutate(("src/dos/rdcuusb.c", "int h(void)", "int k(void) { return OsGetConfig(\"RdcUsbAsked\", 0); }\nint h(void)")),
     "answers the core's setting RdcUsbAsked"),
    ("a listed core setting the host does not answer",
     mutate(("scripts/settings/host-answered.txt", "RdcUsbDebugLevel /Q", "RdcUsbGone fixed\nRdcUsbDebugLevel /Q")),
     "lists RdcUsbGone, which the DOS host does not answer"),
    ("a core setting answered from a switch no driver reads",
     mutate(("scripts/settings/host-answered.txt", "/Q the log", "/NOSUCH the log")),
     "is answered from /NOSUCH, which no driver reads"),
    ("a core setting with a source that is none of the three",
     mutate(("scripts/settings/host-answered.txt", "fixed polling", "maybe polling")),
     "the source of RdcUsbUseInterrupts is fixed, test or a switch"),
    ("test build shadows a fixed serial answer",
     mutate((HOST_FILE, '#ifdef RDCU_ON_CONTRACT\n    else if (same(Name, "RdcUsbSerialRxTransfers"))',
             '#ifdef RDCU_TEST_BUILD\n    else if (same(Name, "RdcUsbSerialRxSize")) v = 512;\n#endif\n'
             '#ifdef RDCU_ON_CONTRACT\n    else if (same(Name, "RdcUsbSerialRxTransfers"))')),
     "serial receive values must match OsGetConfig"),
    ("both builds have a catch-all arm ahead of the serial answers",
     mutate((HOST_FILE, "#ifdef RDCU_ON_CONTRACT",
             "    else if (1) v = 0;\n#ifdef RDCU_ON_CONTRACT")),
     "serial receive values must match OsGetConfig"),
    ("release build has a catch-all arm ahead of the serial answers",
     mutate((HOST_FILE, "#ifdef RDCU_ON_CONTRACT",
             "#ifndef RDCU_TEST_BUILD\n    else if (1) v = 0;\n#endif\n#ifdef RDCU_ON_CONTRACT")),
     "serial receive values must match OsGetConfig"),
    ("test build has an earlier nonserial arm that can also answer serial names",
     mutate((HOST_FILE, "#ifdef RDCU_ON_CONTRACT",
             '#ifdef RDCU_TEST_BUILD\n    else if (same(Name, "RdcUsbDebugLevel") || (o & 1)) v = 0;\n'
             '#endif\n#ifdef RDCU_ON_CONTRACT')),
     "serial receive values must match OsGetConfig"),
    ("serial receives the default transfer count when zero is documented and answered",
     mutate((HOST_FILE, 'same(Name, "RdcUsbSerialRxTransfers")) v = 2;',
             'same(Name, "RdcUsbSerialRxTransfers")) v = 0;'),
            (SWITCH_DOC, "two receive transfers", "0 receive transfers")),
     "serial receive values must reach the class core unchanged"),
    ("serial rounds a documented and answered size to whole packets",
     mutate((HOST_FILE, 'same(Name, "RdcUsbSerialRxSize")) v = 1024;',
             'same(Name, "RdcUsbSerialRxSize")) v = 1025;'),
            (SWITCH_DOC, "1,024 bytes each", "1,025 bytes each")),
     "serial receive values must reach the class core unchanged"),
    ("serial substitutes the default for a documented size outside the adapter range",
     mutate((HOST_FILE, 'same(Name, "RdcUsbSerialRxSize")) v = 1024;',
             'same(Name, "RdcUsbSerialRxSize")) v = 17408;'),
            (SWITCH_DOC, "1,024 bytes each", "17,408 bytes each")),
     "serial receive values must reach the class core unchanged"),
    ("serial host cache loop can use preincrement and compact spacing",
     mutate((HOST_FILE, "    for (i = 0; i < nasked; i++)",
             "    for(i=0;i<nasked;++i)")),
     None),
    ("serial host answer is overwritten after the dispatch",
     mutate((HOST_FILE, "    for (i = 0; i < nasked; i++)",
             "    v = Default;\n    for (i = 0; i < nasked; i++)")),
     "serial receive values must match OsGetConfig"),
    ("serial core linked without either fixed answer",
     mutate((HOST_FILE, '#ifdef RDCU_ON_CONTRACT\n'
             '    else if (same(Name, "RdcUsbSerialRxTransfers")) v = 2;\n'
             '    else if (same(Name, "RdcUsbSerialRxSize")) v = 1024;\n#endif\n', ""),
            (HOST_ANSWERED, "RdcUsbSerialRxTransfers fixed two transfers\n"
             "RdcUsbSerialRxSize fixed 1024 bytes\n", ""),
            (SWITCH_DOC, "| `RdcUsbSerialRxTransfers`, `RdcUsbSerialRxSize` | Set by the driver to "
             "two receive transfers of 1,024 bytes each per USB serial port |\n", "")),
     "serial receive values must match OsGetConfig"),
    ("serial settings missing their documentation row",
     mutate((SWITCH_DOC, "| `RdcUsbSerialRxTransfers`, `RdcUsbSerialRxSize` | Set by the driver to two receive transfers of 1,024 bytes each per USB serial port |\n", "")),
     "RdcUsbSerialRxTransfers must have a table row marked set by the driver"),
    ("a serial setting assigned to an existing switch",
     mutate((HOST_ANSWERED, "RdcUsbSerialRxSize fixed", "RdcUsbSerialRxSize /Q")),
     "RdcUsbSerialRxSize must be answered from fixed, not /Q"),
    ("serial settings documented as user settings",
     mutate((SWITCH_DOC, "Set by the driver", "Set in CONFIG.SYS")),
     "RdcUsbSerialRxSize must have a table row marked set by the driver"),
    ("serial receive size differs from the host answer",
     mutate((SWITCH_DOC, "1,024 bytes", "2,048 bytes")),
     "serial receive values must match OsGetConfig"),
    ("serial host receive size has a C octal prefix",
     mutate((HOST_FILE, 'if (same(Name, "RdcUsbSerialRxSize")) v = 1024;',
             'if (same(Name, "RdcUsbSerialRxSize")) v = 01024;')),
     "serial receive values must match OsGetConfig"),
    ("serial host receive size depends on a driver switch",
     mutate((HOST_FILE, 'if (same(Name, "RdcUsbSerialRxSize")) v = 1024;',
             'if (!(rdcu_opts & OPT_DEBUG) && same(Name, "RdcUsbSerialRxSize")) v = 1024;')),
     "serial receive values must match OsGetConfig"),
    ("serial host receive size is in a disabled branch",
     mutate((HOST_FILE, '    else if (same(Name, "RdcUsbSerialRxSize")) v = 1024;',
             '#if 0\n    else if (same(Name, "RdcUsbSerialRxSize")) v = 1024;\n#endif')),
     "serial receive values must match OsGetConfig"),
    ("serial host receive size is nested under the debug switch",
     mutate((HOST_FILE, '    else if (same(Name, "RdcUsbSerialRxSize")) v = 1024;',
             '    else if (rdcu_opts & OPT_DEBUG) {\n'
             '        if (same(Name, "RdcUsbSerialRxSize")) v = 1024;\n    }')),
     "serial receive values must match OsGetConfig"),
    ("serial host transfer count differs from the documented count",
     mutate((HOST_FILE, 'same(Name, "RdcUsbSerialRxTransfers")) v = 2;',
             'same(Name, "RdcUsbSerialRxTransfers")) v = 3;')),
     "serial receive values must match OsGetConfig"),
    ("OsGetConfig called with a name that is not a literal",
     mutate(("src/dos/rdcuusb.c", "int h(void)", "int k(void) { return OsGetConfig(nm, 0); }\nint h(void)")),
     "a call of OsGetConfig whose name is not a literal"),
    ("the host's list missing",
     mutate(drop=["scripts/settings/host-answered.txt"]),
     "scripts/settings/host-answered.txt is missing"),
    ("an assembly file that calls a profile function",
     mutate(add=[("src/mouse/x.asm", "        call GetProfileInt\n")]),
     "assembly calls a profile function"),
    ("a comment in assembly that names one is none",
     mutate(add=[("src/mouse/x.asm", "        ; GetProfileInt reads it\n")]),
     None),
    ("a double-quoted constant for a switch nobody declared",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp dword [tok], \"FROB\"\n")),
     "declares: 'FROB'"),
    ("a backquoted constant for a switch nobody declared",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp dword [tok], `FR\\x4fB`\n")),
     "declares: 'FROB'"),
    ("a hexadecimal number that spells a switch nobody declared",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp dword [tok], 424F5246h\n")),
     "declares: 'FROB'"),
    ("a 0x number that spells a switch nobody declared",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp dword [tok], 0x424f5246\n")),
     "declares: 'FROB'"),
    ("a decimal number that is a letter nobody declared",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp al, 120\n")),
     "declares: 'x'"),
    ("a symbol defined as a constant that spells a switch nobody declared",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp dword [tok], SW_FROB\n"),
            ("src/dos/rdcudos.asm", "parse_cmdline:\n", "SW_FROB equ 'FROB'\nparse_cmdline:\n")),
     "declares: 'FROB'"),
    ("a %define that is a letter nobody declared",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp al, KCH\n"),
            add=[("src/dos/rdcuwin.inc", "%define KCH 78h\n")]),
     "declares: 'x'"),
    ("a letter tested by another instruction",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        sub al, \"x\"\n")),
     "declares: 'x'"),
    ("a quoted constant in the other parser",
     mutate(("src/dos/rdcuinit.inc", "        cmp al, 'r'\n", "        cmp al, 'r'\n        cmp dword [es:si], \"frob\"\n")),
     "declares: 'frob'"),
    ("a number that is no letters, in a parser, passes",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp di, 70\n        cmp ax, 4095\n")),
     None),
    ("an installer value that is a variable, not listed",
     mutate(("src/installer/rdcuedit.c", "\"RdcUsbWheelLines\", \"3\"", "\"RdcUsbWheelLines\", cur")),
     "writes RdcUsbWheelLines with a value that is not a literal"),
    ("an installer value that is a variable, listed with its reason",
     mutate(("src/installer/rdcuedit.c", "\"RdcUsbWheelLines\", \"3\"", "\"RdcUsbWheelLines\", cur"),
            ("scripts/settings/not-written.txt", "RdcUsbXButtons", "RdcUsbWheelLines the value is chosen at run time\nRdcUsbXButtons")),
     None),
    ("an installer that writes a key twice, once not as the default",
     mutate(("src/installer/rdcuedit.c", "    ini_set(t, WHEELSEC, \"RdcUsbWheelLines\", \"3\");\n",
             "    ini_set(t, WHEELSEC, \"RdcUsbWheelLines\", \"3\");\n    ini_set(t, WHEELSEC, \"RdcUsbWheelLines\", \"5\");\n")),
     "the installer writes RdcUsbWheelLines as 5, and the driver's default is 3"),
    ("a host comparison against a variable",
     mutate(("src/dos/rdcuos.c", "    return v;", "    else if (same(Name, nm)) v = 1;\n    return v;")),
     "uses Name in a form the check does not recognize"),
    ("a host comparison against a copy of the name",
     mutate(("src/dos/rdcuos.c", "    return v;", "    nm = Name;\n    return v;")),
     "uses Name in a form the check does not recognize"),
    ("a host comparison by another function",
     mutate(("src/dos/rdcuos.c", "    return v;", "    if (strcmp(Name, \"RdcUsbOther\") == 0) v = 1;\n    return v;")),
     "uses Name in a form the check does not recognize"),
    ("a host comparison with the arguments the other way round",
     mutate(("src/dos/rdcuos.c", "    return v;", "    else if (same(\"RdcUsbOther\", Name)) v = 1;\n    return v;")),
     "uses Name in a form the check does not recognize"),
    ("a host function not found",
     mutate(("src/dos/rdcuos.c", "ULONG OsGetConfig(", "ULONG OsGetConf(")),
     "the function OsGetConfig is not found"),
    ("a host function defined in another file",
     mutate(add=[("src/dos/rdcuzz.c", "ULONG OsGetConfig(const char *Name, ULONG Default) { return 0; }\n")]),
     "OsGetConfig defined outside src/dos/rdcuos.c"),
    ("a string default that differs from the document's",
     mutate((KEY_DOC, "`a,b`", "`a,c`")),
     "the default of RdcUsbNoAutoScroll is a,c, and the call gives a,b"),
    ("a string default that differs from the installer's",
     mutate(("src/installer/rdcuedit.c", "\"RdcUsbNoAutoScroll\", \"a,b\"", "\"RdcUsbNoAutoScroll\", \"a,x\"")),
     "the installer writes RdcUsbNoAutoScroll as a,x, and the driver's default is a,b"),
    ("a string default through a name assigned elsewhere",
     mutate(("src/wintools/rdcuwhl.c", "int f(void) {\n", "int f(void) {\n    def[0] = 'z';\n    def = other;\n")),
     "which is not defined once in the file"),
    ("a string default through a name not defined",
     mutate(("src/wintools/rdcuwhl.c", "static const char def[] = \"a,\" \"b\";\n", "")),
     "which is not defined once in the file"),
    ("a string default that is an expression",
     mutate(("src/wintools/rdcuwhl.c", ", def, buf", ", get(), buf")),
     "whose section, key and default are not literals"),
    ("a number default that is not a number",
     mutate(("src/wintools/rdcuwhl.c", "\"RdcUsbWheelLines\", 3)", "\"RdcUsbWheelLines\", LINES)")),
     "the default of [RdcUsbWheel] RdcUsbWheelLines is not a number"),
    ("a string default of adjacent literals is read whole",
     mutate((KEY_DOC, "`a,b`", "`a,`")),
     "the default of RdcUsbNoAutoScroll is a,, and the call gives a,b"),
    # the sound settings file's keys (design record 0035, section 5)
    ("a sound key not documented",
     mutate((SOUND_DOC, "| `RdcUsbMixerMaster` | 0 | The master volume |\n", "")),
     "reads RdcUsbMixerMaster and docs/using does not document it"),
    ("a sound key documented that no parser reads",
     mutate((SOUND_DOC, "| `RdcUsbMixerMute` | 0 | 1 mutes the device |\n",
             "| `RdcUsbMixerMute` | 0 | 1 mutes the device |\n| `RdcUsbMixerGhost` | 0 | None |\n")),
     "documents the sound setting RdcUsbMixerGhost, which no parser reads"),
    ("a sound key neither written nor listed",
     mutate(("scripts/settings/not-written.txt", "RdcUsbMixerMute written by the sound test and mixer programs\n", "")),
     "the sound settings file's key RdcUsbMixerMute"),
    ("a listed sound key no parser reads",
     mutate(("scripts/settings/not-written.txt", "RdcUsbMixerMute written",
             "RdcUsbMixerGhost written by a program\nRdcUsbMixerMute written")),
     "lists RdcUsbMixerGhost, which no driver reads"),
    ("a sound key named outside the parser's table",
     mutate(add=[("src/dos/rdcux.c", "const char *s = \"RdcUsbMixerOther\";\n")]),
     "names the sound setting RdcUsbMixerOther outside src/common/rdcuini.c's key table"),
    ("the sound document does not name the section",
     mutate((SOUND_DOC, "`[RdcUsbMixer.XXXXXXXX]`", "[RdcUsbMixer.XXXXXXXX]")),
     "does not name the section [RdcUsbMixer."),
    ("the sound parser's table missing",
     mutate(drop=[INI_PARSER]),
     "src/common/rdcuini.c is missing"),
    ("the section's prefix defined twice",
     mutate(("src/common/rdcuini.h", "#define RDCU_INI_SECTION    \"RdcUsbMixer.\"\n",
             "#define RDCU_INI_SECTION    \"RdcUsbMixer.\"\n"
             "#define RDCU_INI_SECTION    \"RdcUsbMixer.\"\n")),
     "must be defined once"),
    ("a sound key in the parser's table twice",
     mutate(("src/common/rdcuini.c", "    { \"RdcUsbMixerMute\", 1 }\n",
             "    { \"RdcUsbMixerMute\", 1 },\n    { \"RdcUsbMixerMaster\", 2 }\n")),
     "the key RdcUsbMixerMaster is in its table twice"),
    ("the installer writes a sound key",
     mutate(("src/installer/rdcuedit.c", "    ini_set(t, WHEELSEC, \"RdcUsbWheelLines\", \"3\");\n",
             "    ini_set(t, WHEELSEC, \"RdcUsbWheelLines\", \"3\");\n"
             "    ini_set(t, \"RdcUsbMixer.00112233\", \"RdcUsbMixerMute\", \"0\");\n")),
     "the installer writes [RdcUsbMixer.00112233] RdcUsbMixerMute"),
    ("a sound key's row says nothing",
     mutate((SOUND_DOC, "| `RdcUsbMixerMute` | 0 | 1 mutes the device |", "| `RdcUsbMixerMute` | 0 | |")),
     "the row of RdcUsbMixerMute says nothing"),
    # the guard fails closed: every form of a constant, in either parser
    ("a number written 0h... that spells an undeclared switch", PL("cmp dword [tok], 0h%X" % FROB), "declares: 'FROB'"),
    ("a number written 0q... that spells an undeclared switch", PL("cmp dword [tok], 0q%o" % FROB), "declares: 'FROB'"),
    ("a number written 0o... that spells an undeclared switch", PL("cmp dword [tok], 0o%o" % FROB), "declares: 'FROB'"),
    ("a number written with the suffix q that spells an undeclared switch", PL("cmp dword [tok], %oq" % FROB), "declares: 'FROB'"),
    ("a number written with the suffix o that spells an undeclared switch", PL("cmp dword [tok], %oo" % FROB), "declares: 'FROB'"),
    ("a number written 0y... that spells an undeclared switch", PL("cmp dword [tok], 0y%s" % bin(FROB)[2:]), "declares: 'FROB'"),
    ("a number written with the suffix y that spells an undeclared switch", PL("cmp dword [tok], %sy" % bin(FROB)[2:]), "declares: 'FROB'"),
    ("a number written 0t... that spells an undeclared switch", PL("cmp dword [tok], 0t%d" % FROB), "declares: 'FROB'"),
    ("a number written with the suffix t that spells an undeclared switch", PL("cmp dword [tok], %dt" % FROB), "declares: 'FROB'"),
    ("a number written with the suffix d that spells an undeclared switch", PL("cmp dword [tok], %dd" % FROB), "declares: 'FROB'"),
    ("a number written 0d... that spells an undeclared switch", PL("cmp dword [tok], 0d%d" % FROB), "declares: 'FROB'"),
    ("a number written with the suffix x that spells an undeclared switch", PL("cmp dword [tok], 0%Xx" % FROB), "declares: 'FROB'"),
    ("a number written $... that spells an undeclared switch", PL("cmp dword [tok], $0%X" % FROB), "declares: 'FROB'"),
    ("a number with underscores that spells an undeclared switch", PL("cmp dword [tok], 0x42_4F_52_46"), "declares: 'FROB'"),
    ("a number in a form the check does not read", PL("cmp al, 0z12"), "a constant the check cannot read"),
    ("a number with a point", PL("cmp al, 1.5"), "a constant the check cannot read"),
    ("quoted arithmetic that makes a letter nobody declared", PL("cmp al, ('a' + 23)"), "declares: 'x'"),
    ("quoted arithmetic without parentheses", PL("cmp al, 'a'+23"), "declares: 'x'"),
    ("quoted arithmetic through a symbol", mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp al, SW_X\n"),
                                                  add=[("src/dos/rdcuwin.inc", "SW_X equ ('a' + 23)\n")]), "declares: 'x'"),
    ("a shifted and or-ed constant that spells a switch nobody declared", PL("cmp dword [tok], 0x424F << 16 | 0x5246"), "declares: 'FROB'"),
    ("a letter in a backquoted constant written in octal", PL("cmp dword [tok], `\\106\\122\\117\\102`"), "declares: 'FROB'"),
    ("a backquoted constant with an escape the check does not decode", PL("cmp al, `\\q`"), "does not decode"),
    ("a backquoted constant ending in a backslash", PL("cmp al, `a\\`"), "a constant the check cannot read"),
    ("a macro invoked in the parser", PL("mycmp tok, 'FROB'"), "not one a parser may hold, or a macro"),
    ("a macro invoked with a switch's own letters", PL("mycmp tok, 'Q'"), "not one a parser may hold, or a macro"),
    ("a macro directive in the parser", PL("%macro m 0"), "a directive or a macro"),
    ("a data directive in the parser", PL("db 'FROB', 0"), "a directive or a macro"),
    ("a string instruction that compares memory", PL("repe cmpsb"), "a string instruction"),
    ("a memory operand through a register", PL("cmp dword [ebx], 0x424f5246"), "declares: 'FROB'"),
    ("a memory operand with an offset", PL("cmp dword [edi+4], 'FROB'"), "declares: 'FROB'"),
    ("a byte in memory against a letter by decimal", PL("cmp byte [ebx], 120"), "declares: 'x'"),
    ("a byte register against a letter by decimal", PL("cmp al, 120"), "declares: 'x'"),
    ("a 16-bit register against a count of letter value passes", PL("cmp ax, 120"), None),
    ("a 16-bit register against letters by number", PL("cmp ax, 25458"), "declares: 'rc'"),
    ("an index register against a count passes", PL("cmp si, 80"), None),
    ("a macro invoked in the other parser", mutate(("src/dos/rdcuinit.inc", "        cmp al, 'r'\n", "        cmp al, 'r'\n        mycmp 'FROB'\n")), "not one a parser may hold, or a macro"),
    ("data after the routine's return is not its code", mutate(("src/dos/rdcudos.asm", "        ret\ntok", "        ret\n        db 'FROB'\ntok")), None),
    # the host function: braces in strings
    ("a brace in a string before a use of Name in another form",
     mutate(("src/dos/rdcuos.c", "    return v;", "    rdcu_log(\"}\");\n    else if (same(Name, nm)) v = 1;\n    return v;")),
     "uses Name in a form the check does not recognize"),
    ("a brace in a character constant before a use of Name in another form",
     mutate(("src/dos/rdcuos.c", "    return v;", "    c = '}';\n    else if (same(Name, nm)) v = 1;\n    return v;")),
     "uses Name in a form the check does not recognize"),
    ("a brace in a string with an escaped quote before a use of Name",
     mutate(("src/dos/rdcuos.c", "    return v;", "    rdcu_log(\"\\\"}\");\n    else if (same(Name, nm)) v = 1;\n    return v;")),
     "uses Name in a form the check does not recognize"),
    ("a brace in a string, with nothing wrong, passes",
     mutate(("src/dos/rdcuos.c", "    return v;", "    rdcu_log(\"}{\");\n    return v;")),
     None),
    # the installer: one variable among literal writes
    ("a variable write beside a literal write that is not the default, the key listed",
     mutate(("src/installer/rdcuedit.c", "    ini_set(t, WHEELSEC, \"RdcUsbWheelLines\", \"3\");\n",
             "    ini_set(t, WHEELSEC, \"RdcUsbWheelLines\", cur);\n    ini_set(t, WHEELSEC, \"RdcUsbWheelLines\", \"5\");\n"),
            ("scripts/settings/not-written.txt", "RdcUsbXButtons", "RdcUsbWheelLines the value is chosen at run time\nRdcUsbXButtons")),
     "the installer writes RdcUsbWheelLines as 5, and the driver's default is 3"),
    ("a variable write beside a literal write, not listed",
     mutate(("src/installer/rdcuedit.c", "    ini_set(t, WHEELSEC, \"RdcUsbWheelLines\", \"3\");\n",
             "    ini_set(t, WHEELSEC, \"RdcUsbWheelLines\", cur);\n    ini_set(t, WHEELSEC, \"RdcUsbWheelLines\", \"3\");\n")),
     "writes RdcUsbWheelLines with a value that is not a literal"),
    ("COMM needs both integer default probes",
     mutate((COMM_PROFILE, '"COM1Irq", 0,', '"COM1Irq", 1,')),
     "COM1Irq has unexpected profile defaults"),
    ("COMM must use the private profile integer API",
     mutate((COMM_PROFILE,
             'GetPrivateProfileInt("386Enh", "COM1Irq", -1, "SYSTEM.INI")',
             'GetProfileInt("386Enh", "COM1Irq", -1)')),
     "must use GetPrivateProfileInt with SYSTEM.INI"),
    ("COMM must use the private profile string API",
     mutate((COMM_PROFILE,
             'GetPrivateProfileString("386Enh", "COM1Base", "", buf, 6, "SYSTEM.INI")',
             'GetProfileString("386Enh", "COM1Base", "", buf, 6)')),
     "must use GetPrivateProfileString with SYSTEM.INI"),
    ("COMM override reads must target SYSTEM.INI",
     mutate((COMM_PROFILE, '"COM1Irq", -1, "SYSTEM.INI"', '"COM1Irq", -1, "OTHER.INI"')),
     "must read SYSTEM.INI"),
    ("COMM override filename may be a constant",
     mutate((COMM_PROFILE, '    char buf[6];',
             '    static const char file[] = "SYSTEM.INI";\n    char buf[6];'),
            (COMM_PROFILE, '"COM1Base", "", buf, 6, "SYSTEM.INI"',
             '"COM1Base", "", buf, sizeof(buf), file')),
     None),
    ("COMM override filename constant must denote SYSTEM.INI",
     mutate((COMM_PROFILE, '    char buf[6];',
             '    static const char file[] = "OTHER.INI";\n    char buf[6];'),
            (COMM_PROFILE, '"COM1Base", "", buf, 6, "SYSTEM.INI"',
             '"COM1Base", "", buf, sizeof(buf), file')),
     "must read SYSTEM.INI"),
    ("COMM integer probes must start with -1",
     mutate((COMM_PROFILE, '"COM1Irq", -1,', '"COM1Irq", 0,'),
            (COMM_PROFILE, 'return irq == -1 ? GetPrivateProfileInt("386Enh", "COM1Irq", 0,',
             'return irq == 0 ? GetPrivateProfileInt("386Enh", "COM1Irq", -1,')),
     "COM1Irq has unexpected profile defaults"),
    ("COMM integer fallback needs an equality test",
     mutate((COMM_PROFILE, 'irq == -1 ?', 'irq != -1 ?')),
     "COM1Irq must guard the second probe with the -1 sentinel"),
    ("COMM accepts the driver's unsigned sentinel pattern",
     mutate((COMM_PROFILE, '    return irq == -1 ? GetPrivateProfileInt("386Enh", "COM1Irq", 0, "SYSTEM.INI") : irq;',
             '    if (irq == 0xFFFFu && GetPrivateProfileInt("386Enh", "COM1Irq", 0, "SYSTEM.INI") == 0)\n'
             '        return 0;\n    return irq;')),
     None),
    ("COMM rejects an inverted unsigned sentinel test",
     mutate((COMM_PROFILE, '    return irq == -1 ? GetPrivateProfileInt("386Enh", "COM1Irq", 0, "SYSTEM.INI") : irq;',
             '    if (irq != 0xFFFFu && GetPrivateProfileInt("386Enh", "COM1Irq", 0, "SYSTEM.INI") == 0)\n'
             '        return 0;\n    return irq;')),
     "COM1Irq must guard the second probe with the -1 sentinel"),
    ("the installer must preserve hardware overrides with computed values",
     mutate(("src/installer/rdcuedit.c", '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);',
             '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);\n'
             '    ini_set(t, "386Enh", "COM1Irq", cur);')),
     "writes preserved hardware override [386Enh] COM1Irq"),
    ("the installer must preserve hardware overrides with literal values",
     mutate(("src/installer/rdcuedit.c", '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);',
             '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);\n'
             '    ini_set(t, "386Enh", "COM1Irq", "4");')),
     "writes preserved hardware override [386Enh] COM1Irq"),
    ("the installer must preserve hardware overrides with INI whitespace",
     mutate(("src/installer/rdcuedit.c", '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);',
             '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);\n'
             '    ini_set(t, "386Enh", "COM1Irq ", cur);')),
     "writes preserved hardware override [386Enh] COM1Irq"),
    ("the installer must resolve a padded enhanced-mode section when writing",
     mutate(("src/installer/rdcuedit.c", '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);',
             '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);\n'
             '    ini_set(t, " 386Enh ", "COM2Irq\\t", cur);')),
     "writes preserved hardware override [386Enh] COM2Irq"),
    ("the editor deletion uses the exact section and key",
     mutate(add=[("src/installer/padded.c", 'void f(TEXT *t) {\n'
                  '    ini_del(t, " 386Enh ", "COM2Irq");\n'
                  '    ini_del(t, "386Enh", "COM2Irq\\t");\n}\n')]),
     None),
    ("a parameter shadows a section constant",
     mutate(add=[("src/installer/shadow.c", 'static const char section[] = "other";\n'
                  'void shadow(TEXT *t, const char *section) {\n'
                  '    ini_set(t, section, "COM1Irq", "4");\n}\n')]),
     "names a section the check cannot read: section"),
    ("a parameter shadows a key constant",
     mutate(add=[("src/installer/shadow.c", 'static const char key[] = "other";\n'
                  'void shadow(TEXT *t, const char *key) {\n'
                  '    ini_set(t, "386Enh", key, "4");\n}\n')]),
     "writes to [386Enh] with a key the check cannot read: key"),
    ("a constant in an ended scope cannot supply the key",
     mutate(add=[("src/installer/scope.c", 'void first(void) { const char key[] = "other"; }\n'
                  'void second(TEXT *t) { ini_set(t, "386Enh", key, "4"); }\n')]),
     "writes to [386Enh] with a key the check cannot read: key"),
    ("an undefined macro cannot supply a parameter's value",
     mutate(add=[("src/installer/shadow.c", '#define key "other"\n#undef key\n'
                  'void shadow(TEXT *t, const char *key) {\n'
                  '    ini_set(t, "386Enh", key, "COM1Irq");\n}\n')]),
     "writes to [386Enh] with a key the check cannot read: key"),
    ("an unrelated source cannot supply a parameter's value",
     mutate(add=[("src/installer/unrelated.c", '#define key "other"\n'),
                 ("src/installer/shadow.c", 'void shadow(TEXT *t, const char *key) {\n'
                  '    ini_set(t, "386Enh", key, "COM1Irq");\n}\n')]),
     "writes to [386Enh] with a key the check cannot read: key"),
    ("an include after the call cannot supply a parameter's value",
     mutate(add=[("src/installer/late.h", '#define key "other"\n'),
                 ("src/installer/shadow.c", 'void shadow(TEXT *t, const char *key) {\n'
                  '    ini_set(t, "386Enh", key, "COM1Irq");\n}\n#include "late.h"\n')]),
     "writes to [386Enh] with a key the check cannot read: key"),
    ("a later undef leaves the earlier call's macro in force",
     mutate(add=[("src/installer/resolved.c", '#define key "COM1Irq"\n'
                  'void f(TEXT *t) { ini_set(t, "386Enh", key, "4"); }\n#undef key\n')]),
     "writes preserved hardware override [386Enh] COM1Irq"),
    ("the installer must preserve hardware overrides named by macros",
     mutate(("src/installer/rdcuedit.c", '#include "rdcuedit.h"', '#include "rdcuedit.h"\n#include "overrides.h"'),
            ("src/installer/rdcuedit.c", '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);',
             '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);\n'
             '    ini_set(t, ENHSEC, PORTIRQ, cur);'),
            add=[("src/installer/overrides.h", '#define ENHSEC "386Enh"\n#define PORTIRQ "COM1Irq"\n')]),
     "writes preserved hardware override [386Enh] COM1Irq"),
    ("a macro can change a writable key before a write",
     mutate(add=[("src/installer/macro-write.c", '#define CHANGE_KEY() (key = "COM1Irq")\n'
                  'void f(TEXT *t) {\n'
                  '    const char *key = "other";\n'
                  '    CHANGE_KEY();\n'
                  '    ini_set(t, "386Enh", key, "4");\n}\n')]),
     "writes to [386Enh] with a key the check cannot read: key"),
    ("a macro shadows an immutable key",
     mutate(add=[("src/installer/macro-shadow.c", '#define SHADOW static const char key[] = "COM1Irq"\n'
                  'static const char key[] = "other";\n'
                  'void f(TEXT *t) { SHADOW; ini_set(t, "386Enh", key, "4"); }\n')]),
     "writes to [386Enh] with a key the check cannot read: key"),
    ("an included macro declares a shadow using a parameter",
     mutate(add=[("src/installer/macro-shadow.h", '#define DECLARE(n) static const char n[] = "COM1Irq"\n#define NAME key\n'),
                 ("src/installer/macro-shadow.c", '#include "macro-shadow.h"\n'
                  'static const char key[] = "other";\n'
                  'void f(TEXT *t) { DECLARE(NAME); ini_set(t, "386Enh", key, "4"); }\n')]),
     "writes to [386Enh] with a key the check cannot read: key"),
    ("an angle include uses the installer include directory",
     mutate(add=[("src/installer/macro-shadow.h", '#define SHADOW static const char key[] = "COM1Irq"\n'),
                 ("src/installer/sub/macro-shadow.c", '#include <macro-shadow.h>\n'
                  'static const char key[] = "other";\n'
                  'void f(TEXT *t) { SHADOW; ini_set(t, "386Enh", key, "4"); }\n')]),
     "writes to [386Enh] with a key the check cannot read: key"),
    ("a literal macro resolves through the installer include directory",
     mutate(add=[("src/installer/override.h", '#define KEY "COM1Irq"\n'),
                 ("src/installer/sub/override.c", '#include <override.h>\n'
                  'void f(TEXT *t) { ini_set(t, "386Enh", KEY, "4"); }\n')]),
     "writes preserved hardware override [386Enh] COM1Irq"),
    ("a macro-expanded include can shadow an immutable key",
     mutate(add=[("src/installer/macro-shadow.h", '#define SHADOW static const char key[] = "COM1Irq"\n'),
                 ("src/installer/macro-shadow.c", '#define HEADER "macro-shadow.h"\n#include HEADER\n'
                  'static const char key[] = "other";\n'
                  'void f(TEXT *t) { SHADOW; ini_set(t, "386Enh", key, "4"); }\n')]),
     "writes to [386Enh] with a key the check cannot read: key"),
    ("an unresolved angle include can shadow an immutable key",
     mutate(add=[("src/installer/macro-shadow.c", '#include <unknown.h>\n'
                  'static const char key[] = "other";\n'
                  'void f(TEXT *t) { ini_set(t, "386Enh", key, "4"); }\n')]),
     "writes to [386Enh] with a key the check cannot read: key"),
    ("a declaration macro after the last write leaves its binding alone",
     mutate(add=[("src/installer/late.c", 'static const char key[] = "other";\n'
                  'void f(TEXT *t) { ini_set(t, "386Enh", key, "4"); }\n'
                  '#define LATE_TYPE long\n')]),
     None),
    ("an unresolved include after the last write leaves its binding alone",
     mutate(add=[("src/installer/late.c", 'static const char key[] = "other";\n'
                  'void f(TEXT *t) { ini_set(t, "386Enh", key, "4"); }\n'
                  '#include <unknown.h>\n')]),
     None),
    ("a macro can paste tokens into a shadowing name",
     mutate(add=[("src/installer/macro-shadow.c", '#define JOIN(a, b) a##b\n'
                  'static const char key[] = "other";\n'
                  'void f(TEXT *t) { static const char JOIN(k, ey)[] = "COM1Irq";\n'
                  '    ini_set(t, "386Enh", key, "4"); }\n')]),
     "writes to [386Enh] with a key the check cannot read: key"),
    ("the installer must preserve overrides named by constant pointers",
     mutate(add=[("src/installer/const-key.c", 'void f(TEXT *t) {\n'
                  '    char const *const key = "COM1Irq";\n'
                  '    ini_set(t, "386Enh", key, "4");\n}\n')]),
     "writes preserved hardware override [386Enh] COM1Irq"),
    ("the installer must preserve hardware overrides named by local constants",
     mutate(("src/installer/rdcuedit.c", '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);',
             '    const char section[] = "386Enh";\n'
             '    const char key[] = "COM1Irq";\n'
             '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);\n'
             '    ini_set(t, section, key, cur);')),
     "writes preserved hardware override [386Enh] COM1Irq"),
    ("the installer must preserve hardware overrides named by adjacent literals",
     mutate(("src/installer/rdcuedit.c", '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);',
             '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);\n'
             '    ini_set(t, "386" "Enh", "COM1" /* port */ "Irq", cur);')),
     "writes preserved hardware override [386Enh] COM1Irq"),
    ("the installer must preserve hardware overrides through the private profile API",
     mutate(("src/installer/rdcuedit.c", '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);',
             '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);\n'
             '    WritePrivateProfileString("386Enh", "COM1Irq", cur, "SYSTEM.INI");')),
     "writes preserved hardware override [386Enh] COM1Irq"),
    ("the installer must resolve keys written to the enhanced-mode section",
     mutate(("src/installer/rdcuedit.c", '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);',
             '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);\n'
             '    ini_set(t, "386Enh", keys[index(1, 2)], cur);')),
     "writes to [386Enh] with a key the check cannot read"),
    ("the installer must preserve overrides through the profile API with constant names",
     mutate(("src/installer/rdcuedit.c", '#include "rdcuedit.h"', '#include "rdcuedit.h"\n#include "overrides.h"'),
            ("src/installer/rdcuedit.c", '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);',
             '    static const char key[] = "COM2" "Base";\n'
             '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);\n'
             '    WriteProfileString(ENHSEC, key, cur);'),
            add=[("src/installer/overrides.h", '#define ENHSEC "386" "Enh"\n')]),
     "writes preserved hardware override [386Enh] COM2Base"),
    ("the installer must preserve hardware overrides when deleting a key",
     mutate(("src/installer/rdcuedit.c", '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);',
             '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);\n'
             '    ini_del(t, "386Enh", "COM4FIFO");')),
     "deletes preserved hardware override [386Enh] COM4FIFO"),
    ("the installer must preserve hardware overrides when deleting a section",
     mutate(("src/installer/rdcuedit.c", '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);',
             '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);\n'
             '    ini_del_sec(t, "386Enh");')),
     "writes to [386Enh] with a key the check cannot read"),
    ("the installer may write an unrelated enhanced-mode key",
     mutate(("src/installer/rdcuedit.c", '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);',
             '    const char section[] = "386Enh";\n'
             '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);\n'
             '    ini_set(t, section, "Other" "Key", cur);')),
     None),
    ("the installer must preserve hardware overrides even without a corresponding read",
     mutate(("src/installer/rdcuedit.c", '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);',
             '    ini_set(t, OWNSEC, "RdcUsbOldMouse", cur);\n'
             '    ini_set(t, "386enh", "com4fifo", "1");')),
     "writes preserved hardware override [386enh] com4fifo"),
    ("COMM needs its own documented key",
     mutate((COMM_DOC, "| `COM1Base` | | Base |\n", "")),
     "a table row of docs/using/win3-comm.md"),
    ("COMM does not exempt other [386Enh] settings",
     mutate((COMM_PROFILE, '"COM1Base"', '"COM1Unknown"')),
     "a profile setting not named RdcUsb"),
    ("a key read with two defaults",
     mutate(("src/wintools/rdcuwhl.c", "    b = ", "    e = GetProfileInt(\"RdcUsbWheel\", \"RdcUsbWheelLines\", 5);\n    b = ")),
     "is read with two defaults"),
    ("a settings call in a comment is no setting",
     mutate(("src/wintools/rdcuwhl.c", "    b = ", "    /* GetProfileInt(\"RdcUsbWheel\", \"RdcUsbNope\", 1) */\n    b = ")),
     None),
    ("a table of optab with a line it cannot read",
     mutate(("src/dos/rdcudos.asm", "        dd OPT_COM1\n", "        dd OPT_COM1\n        times 4 db 9\n")),
     "optab holds a line the check cannot read"),
    ("%[...] expansion as the instruction", PL("%[OP] al, 'x'"), "a directive or a macro"),
    ("%[...] expansion in an operand",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp al, %[KX]\n"),
            add=[("src/dos/rdcuwin.inc", "%define KX 'x'\n")]),
     "a directive or a macro"),
    ("a token pasted by %+ in a parser", PL("cmp al, K%+X"), "a directive or a macro"),
    ("an instruction's name defined as a macro",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        push 120\n"),
            add=[("src/dos/rdcuwin.inc", "%macro push 1\n        cmp al, %1\n%endmacro\n")]),
     "a name the preprocessor defines"),
    ("an instruction's name defined by %define",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        LEA si, 120\n"),
            add=[("src/dos/rdcuwin.inc", "%idefine lea cmp\n")]),
     "a name the preprocessor defines"),
    ("a local .equ constant that spells a switch nobody declared",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp dword [tok], .SWF\n"),
            ("src/dos/rdcudos.asm", "parse_cmdline:\n", ".SWF equ 'FROB'\nparse_cmdline:\n")),
     "declares: 'FROB'"),
    ("a local .equ constant named with its routine",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp dword [tok], parse_cmdline.SWF\n"),
            ("src/dos/rdcudos.asm", "parse_cmdline:\n", ".SWF equ 'FROB'\nparse_cmdline:\n")),
     "declares: 'FROB'"),
    ("an equ written with a colon",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp dword [tok], SWC\n"),
            ("src/dos/rdcudos.asm", "parse_cmdline:\n", "SWC: equ 'FROB'\nparse_cmdline:\n")),
     "declares: 'FROB'"),
    ("a local .equ inside a parser", PL(".SWF equ 'FROB'"), "a line the check cannot read"),
    ("a symbol defined twice, differently",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp al, KQ\n"),
            add=[("src/dos/rdcuwin.inc", "%define KQ 'Q'\n"), ("src/dos/rdcuwi2.inc", "%define KQ 'x'\n")]),
     "a constant the check cannot read"),
    ("a %xdefine that is a letter nobody declared",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp al, KX2\n"),
            add=[("src/dos/rdcuwin.inc", "%xdefine KX2 'x'\n")]),
     "declares: 'x'"),
    ("a negative constant whose low byte is a letter nobody declared", PL("cmp al, -136"), "declares: 'x'"),
    ("a complement whose low byte is a letter nobody declared", PL("cmp al, ~0FF87h"), "declares: 'x'"),
    ("a negative constant divided as NASM divides, unsigned", PL("cmp al, (0 - 136) / 1"), "declares: 'x'"),
    ("a signed division of a negative constant", PL("cmp ax, -0x7978 // -1"), "declares: 'xy'"),
    ("a division by zero", PL("cmp al, 120 / 0"), "a constant the check cannot read"),
    ("a comparison operator in a constant", PL("cmp al, 120 == 120"), "a constant the check cannot read"),
    ("a define whose name is made by %[...] expansion",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        nop\n"),
            add=[("src/dos/rdcuwin.inc", "%define OP nop\n%define %[OP] cmp al,120\n")]),
     "whose name the check cannot read"),
    ("a macro whose name is pasted by %+",
     mutate(add=[("src/dos/rdcuwin.inc", "%macro n%+op 0\n        cmp al, 120\n%endmacro\n")]),
     "whose name the check cannot read"),
    ("an instruction's name made by %deftok",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        xchg al, 120\n"),
            add=[("src/dos/rdcuwin.inc", "%deftok xchg 'cmp'\n")]),
     "a name the preprocessor defines"),
    ("an equ after a colon with no space",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp al, SWC\n"),
            ("src/dos/rdcudos.asm", "parse_cmdline:\n", "SWC:equ 'x'\nparse_cmdline:\n")),
     "declares: 'x'"),
    ("an equ with no space before its value",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp al, SWD\n"),
            ("src/dos/rdcudos.asm", "parse_cmdline:\n", "SWD equ'x'\nparse_cmdline:\n")),
     "declares: 'x'"),
    ("a right shift of a negative constant, unsigned in NASM", PL("cmp al, (-1 >> 57)-7"), "declares: 'x'"),
    ("a right shift of a complement, unsigned in NASM", PL("cmp al, (~0 >> 57)-7"), "declares: 'x'"),
    ("a signed right shift", PL("cmp al, (-1 >>> 57)+121"), "declares: 'x'"),
    ("a shift of 64 or more", PL("cmp al, 1 << 64"), "a constant the check cannot read"),
    ("a define named as a byte register",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp al, bl\n"),
            add=[("src/dos/rdcuwin.inc", "%define bl 'x'\n")]),
     "declares: 'x'"),
    ("a case-insensitive define named as a register",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp ax, BX\n"),
            add=[("src/dos/rdcuwin.inc", "%idefine bx 'xy'\n")]),
     "declares: 'xy'"),
    ("a define named as a register, inside a memory operand",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp al, [si+bx]\n"),
            add=[("src/dos/rdcuwin.inc", "%define bx 0\n")]),
     "other than as a whole constant"),
    ("nested defines expanded as text, with NASM's precedence",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp ax, bl\n"),
            add=[("src/dos/rdcuwin.inc", "%define A 1+1\n%define bl A*23129\n")]),
     "declares: 'ZZ'"),
    ("a define expanded as text in an equ",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp ax, SWE\n"),
            ("src/dos/rdcudos.asm", "parse_cmdline:\n", "SWE equ A*23129\nparse_cmdline:\n"),
            add=[("src/dos/rdcuwin.inc", "%define A 1+1\n")]),
     "declares: 'ZZ'"),
    ("a size keyword in a define's text",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp ax, bl\n"),
            add=[("src/dos/rdcuwin.inc", "%define bl word 0x5A5A\n")]),
     "declares: 'ZZ'"),
    ("a define that stands for a memory operand",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp al, bl\n"),
            add=[("src/dos/rdcuwin.inc", "%define bl [si]\n")]),
     "stands for a memory operand"),
    ("an equ whose name is written with NASM's $ escape",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp ax, SWC\n"),
            ("src/dos/rdcudos.asm", "parse_cmdline:\n", "$SWC:equ 0x5A5A\nparse_cmdline:\n")),
     "declares: 'ZZ'"),
    ("a use of a symbol written with NASM's $ escape",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp ax, $SWC\n"),
            ("src/dos/rdcudos.asm", "parse_cmdline:\n", "SWC equ 0x5A5A\nparse_cmdline:\n")),
     "declares: 'ZZ'"),
    ("a define named $bl, used as $bl",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp al, $bl\n"),
            add=[("src/dos/rdcuwin.inc", "%define $bl 'x'\n")]),
     "declares: 'x'"),
    ("a define named $bl leaves the register bl alone, and passes",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp al, bl\n"),
            add=[("src/dos/rdcuwin.inc", "%define $bl 'x'\n")]),
     None),
    ("a number written $0... is no escaped name, and passes",
     mutate(("src/dos/rdcudos.asm", "        cmp word [tok], 'Q'\n", "        cmp word [tok], 'Q'\n        cmp ax, $0FFFF\n")),
     None),
]


def self_test():
    for what, files, want in CASES:
        got = check_tree(files)
        if want is None:
            if got:
                print("ERROR: settings check self-test: %s: %d problems found, none expected, the first: %s. "
                      "The check is broken; nothing was checked." % (what, len(got), got[0]))
                return None
        else:
            if not any(want in p for p in got):
                print("ERROR: settings check self-test: %s: no problem holding '%s' was raised (%d raised). "
                      "The check is broken; nothing was checked." % (what, want, len(got)))
                return None
    return len(CASES)


def read_tree(root):
    """The files the check reads, as text, by their path from the root."""
    files = {}
    for sub in ("src", "docs/using", "scripts/settings"):
        base = os.path.join(root, *sub.split("/"))
        for d, dirs, names in os.walk(base):
            dirs.sort()
            for n in sorted(names):
                full = os.path.join(d, n)
                rel = os.path.relpath(full, root).replace(os.sep, "/")
                if rel != CLASS_PIN and not rel.endswith(SOURCE_EXT + (".md", ".txt")):
                    continue
                with open(full, "rb") as f:
                    files[rel] = f.read().decode("ascii", "replace")
    return files


def main(argv):
    root = REPO
    only_cases = False
    class_dir = None
    args = list(argv)
    while args:
        a = args.pop(0)
        if a == "--self-test":
            only_cases = True
        elif a == "--root" and args:
            root = os.path.abspath(args.pop(0))
        elif a == "--class-dir" and args:
            class_dir = args.pop(0)
        else:
            print("usage: check-settings.py [--self-test] [--root DIR] [--class-dir DIR]")
            return 2
    cases = self_test()
    if cases is None:
        return 1
    if only_cases:
        print("OK: settings check self-test: %d cases" % cases)
        return 0
    try:
        files = read_tree(root)
        class_dir = class_dir or os.environ.get("RDCU_CLASS")
        if "src/basic/uas" in files.get(CLASS_PIN, ""):
            folders = [class_dir] if class_dir else [
                os.path.join(root, "tools", "rdc-usb-function-drivers"),
                os.path.join(root, "..", "rdc-usb-function-drivers")]
            paths = [os.path.join(folder, UAS_ENGINE) for folder in folders]
            engine = next((path for path in paths if os.path.isfile(path)), None)
            if engine or class_dir:
                with open(engine or paths[0], encoding="ascii") as source:
                    files[UAS_ENGINE] = source.read()
            else:
                print("UAS class source not present: settings table not checked")
    except (OSError, UnicodeError) as e:
        print("ERROR: settings check: a file could not be read: %s" % e)
        return 1
    problems = check_tree(files)
    if problems:
        print("ERROR: settings check: every switch and setting a driver reads must be written by the "
              "installer and documented in docs/using/:")
        for p in problems:
            print("  " + p)
        return 1
    pr = []
    switches = switches_of(files, pr)
    keys = keys_read(files, pr)
    ini = ini_keys(files, pr)
    print("OK: settings check: %d switches and %d settings read, and %d sound settings, each documented and "
          "written or listed (%d self-test cases)" % (len(switches), len(keys), len(ini), cases))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
