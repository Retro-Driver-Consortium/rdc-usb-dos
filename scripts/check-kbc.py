"""Guard against accidental keyboard controller command regressions (record 0003, section 9).

This source check includes inactive C branches. It rejects unaudited inline
assembly output and checks port expressions in the forms it evaluates.
The source of each drained queue entry remains a manual invariant.
"""

import argparse
import ast
from collections import Counter
import operator
from pathlib import Path
import re
import sys


C_SUFFIXES = {".c", ".h"}
ASM_SUFFIXES = {".asm", ".inc"}
SAFE_COMMANDS = {0xD2, 0xD3, 0xFE}
KBC_PORTS = {0x60, 0x64}
QUEUE = "src/dos/rdcukq.c"
SHELL = "src/dos/rdcudos.asm"
C_NONCODE = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'',
                       re.DOTALL)
# The repository wrappers are listed alongside the compiler I/O functions.
C_WRITES = (
    r"_?(?:outb|outw|outl|outp|outpw|outpd|outportb|out8|out16|out32)"
    r"|RdcuSvcIoOut(?:8|16|32)|irq_out(?:8|16|32)|k4_out8|pit_outb|rtc_outb|com_out"
)
C_CALL = re.compile(r"\(\s*(kq_put)\s*\)\s*\(|\b(kq_put|" + C_WRITES + r")\s*\(")
C_WRITER = re.compile(r"\b(?:" + C_WRITES + r")\b")
C_CAST_MASKS = {
    "u8": 0xFF, "unsigned char": 0xFF, "BYTE": 0xFF,
    "u16": 0xFFFF, "unsigned short": 0xFFFF, "WORD": 0xFFFF,
    "u32": 0xFFFFFFFF, "unsigned long": 0xFFFFFFFF,
}
C_CAST = r"\(\s*(?:" + "|".join(r"\s+".join(name.split()) for name in C_CAST_MASKS) + r")\s*\)"
C_PARAM = re.compile(r"(?:[A-Za-z_]\w*\s+)+[A-Za-z_]\w*|void|u8|u16|u32|int|char")
C_SIGNATURE = re.compile(r"\b(?:void|int|unsigned|u8|u16|u32)\s+$")
C_FUNCTION = re.compile(r"\b(?:void|int)\s+(\w+)\s*\(([^()]*)\)\s*\{")
C_QUEUE_ELEMENT = re.compile(r"(?:(\+\+|--)\s*)?(\bcb\s*->\s*kq|\bkq2)\s*\[")
C_STORE_OP = re.compile(r"\s*(\+\+|--|(?:[+*/%&|^\-]|<<|>>)?=(?!=))")
C_ARG_TOKEN = re.compile(r"[(),;]")
C_BRACKET = re.compile(r"[\[\];]")
C_QUEUE_WORD = {"(u16)(((u16)cmd<<8)|data)", "(cmd<<8)|data"}
C_DRAIN_LOAD = re.compile(r"\be\s*=\s*cb\s*->\s*kq\s*\[\s*cb\s*->\s*kq_tail\s*\]\s*;\s*")
C_DRAIN_WRITE = re.compile(r"outb\s*\(\s*0x64\s*,\s*\(\s*u8\s*\)\s*"
                           r"\(\s*e\s*>>\s*8\s*\)\s*\)\s*;")
C_DRAIN_DATA = re.compile(
    r"\s*for\s*\(\s*i\s*=\s*0\s*;\s*i\s*<\s*10000\s*&&\s*"
    r"\(\s*inb\s*\(\s*0x64\s*\)\s*&\s*0x02\s*\)\s*;\s*i\+\+\s*\)\s*;\s*"
    r"if\s*\(\s*i\s*==\s*10000\s*\)\s*return\s*;\s*"
    r"(?P<write>outb\s*\(\s*0x60\s*,\s*\(\s*u8\s*\)\s*e\s*\)\s*;)"
)
ASM_LABEL = re.compile(r"([\w.$?@]+):\s*(.*)")
ASM_CONSTANT = re.compile(r"(?:%define\s+(\w+)\s+|(\w+)\s+equ\s+)(.+)")
ASM_DRAIN = ("mov ax,[cs:cb+cb_kq+bx]", "xchg al,ah")
BINOPS = {ast.Add: operator.add, ast.Sub: operator.sub,
          ast.BitOr: operator.or_, ast.LShift: operator.lshift}

# Existing computed writes from the source audit. Match arguments and limit
# occurrences so that new calls do not inherit an exception for the file.
C_INDIRECT = {
    "src/comm/rdcucomd.c": [
        ("outb", "d->host.io.ctx", "pic", "0x0A"),
        ("outb", "ur->io.ctx", "pic", "(unsignedchar)(mask|bit)"),
        ("outb", "ur->io.ctx", "pic", "mask"), ("outb", "p->ur.io.ctx", "pic", "mask"),
    ],
    "src/comm/rdcucomu.c": [("outb", "ur->io.ctx", "ur->base+reg", "value")],
    "src/dos/rdcuplat.c": [
        ("outb", "com_port", "(u8)c"), ("outb", "crtc", "0x0E"), ("outb", "crtc", "0x0F"),
        ("outb", "(u16)(crtc+1)", "(u8)(pos>>8)"), ("outb", "(u16)(crtc+1)", "(u8)pos"),
    ],
    # The built-in driver's screen log and COM1 line: the text console's cursor, and the
    # UART the log goes to.
    "src/builtin/dos/rdculapd.c": [
        ("outb", "crtc", "0x0E"), ("outb", "crtc", "0x0F"),
        ("outb", "(u16)(crtc+1)", "(u8)(pos>>8)"), ("outb", "(u16)(crtc+1)", "(u8)pos"),
        ("outb", "com_port", "(u8)c"),
    ],
    # rdc-winhid's kbc.c writes to the controller through this forward, which says so to the
    # loader first; the ports and values are that file's.
    "src/builtin/dos/rdculapk.c": [("outb", "port", "v")],
    # RDCULAP.386 (record 0060): the same file's writes in Windows, all by lap_outb, while one
    # of its steps holds the controller.
    "src/builtin/vxd/rdculavh.c": [("outb", "port", "v")],
    # The serial screen's port, from the BIOS's table and never below 100h (rdculapt.c), and
    # the interrupt controllers' masks.
    "src/builtin/dos/rdculapu.c": [
        ("outb", "(u16)at", "(u8)v"),
        ("outb", "pic(irq)", "(u8)(inb(pic(irq))&~(1U<<(irq&7)))"),
        ("outb", "pic(irq)", "(u8)(inb(pic(irq))|(1U<<(irq&7)))"),
    ],
    # The timer chip clock's writer: its ports are src/dos/rdcupit.c's, the timer chip's.
    "src/builtin/dos/pitmodel.h": [("outb", "p", "v")],
    "src/dos/rdcuos.c": [("outb", "(u16)(0xCFC+(off&3))", "(u8)val"),
                         ("outw", "(u16)(0xCFC+(off&2))", "(u16)val")],
    "src/dos/rdcupit.c": [("outb", "p", "v")],
    "src/dos/rdcurtc.c": [("outb", "p", "v")],
    "src/dos/rdcusvc.c": [("outb", "(u16)port", "value"), ("outw", "(u16)port", "value"),
                         ("outl", "(u16)port", "value")],
    "src/dos/rdcuusbc.c": [
        ("outb", "(u16)port", "(u8)v"), ("outb", "(u16)port", "(u8)v"),
        ("outw", "(u16)port", "(u16)v"), ("outl", "(u16)port", "v"),
    ],
    "src/dos/rdcuirq.c": [("out8", "port", "c->in8(port)|(1u<<(line&7))"),
                         ("out8", "port", "c->in8(port)&~(1u<<(line&7))&0xFF"),
                         ("out16", "0xCFC+(off&2)", "v&0xFFFF")],
    # Audited host-service forwards of caller-supplied controller I/O, as in DOS.
    "src/vxd/rdcuvsvc.c": [("outb", "(u16)port", "value"), ("outw", "(u16)port", "value"),
                          ("outl", "(u16)port", "value")],
}
# Queue entries whose command is not the controller's: a mark for the resident part, which
# takes them out of the queue itself and sends each byte with a literal D2h (record 0061).
C_QUEUED = {"src/builtin/dos/rdculapd.c": [("KY_OURS", "byte")]}
# The host_out callback forwards its UART address unchanged. The address
# source is audited separately (record 0003, section 9).
UART_FORWARD = re.compile(
    r"static\s+void\s+host_out\s*\(\s*void\s*\*\s*ctx\s*,\s*unsigned\s+port\s*,\s*"
    r"unsigned\s+char\s+value\s*\)\s*\{\s*\(void\)ctx\s*;\s*"
    r"(?P<write>com_out\s*\(\s*port\s*,\s*value\s*\)\s*;)\s*\}"
)
# PIC and PCI paths with DX live across control flow. Each output is paired
# with its preceding instruction, with a limit for each pair.
ASM_INDIRECT = {
    # The serial screen's interrupt enable register, twice off and once on, and the line's mask.
    "src/builtin/dos/rdculapu.inc": [
        ("xor al,al", "out dx,al"), ("xor al,al", "out dx,al"), ("mov al,[srb_ier]", "out dx,al"),
        ("or al,ah", "out dx,al"),
    ],
    "src/comm/rdcucomi.asm": [
        ("mov al,pic_read_isr", "out dx,al"), ("mov al,pic_read_irr", "out dx,al"),
        ("or al,ch", "out dx,al"), ("and al,ch", "out dx,al"),
        ("or al,ch", "out dx,al"), ("or al,[si+s_mask]", "out dx,al"),
    ],
    "src/dos/rdcuirqs.inc": [
        ("or eax,80000004h", "out dx,eax"), ("or ax,0400h", "out dx,ax"),
        ("mov eax,edi", "out dx,eax"),
    ],
}


# RDCULAP.386's own writes to the controller (design record 0060, section 3), each once.
C_KBC = {
    # An owed command: pay()'s callers pass A7h (aux port off), A8h (on again, for another
    # driver of it) or AEh (keyboard on).
    "src/builtin/vxd/rdculavh.c": [("outb", "0x64", "command")],
}


# The built-in driver's controller module owns the controller's aux port (design record 0058,
# sections 6 and 9). Each of its writes to port 60h or 64h is named with the two
# instructions before it, once.
BUILTIN_KBC = {
    "src/builtin/dos/rdculap.asm": {
        # AEh at INT 19h, after ten seconds of a controller that takes nothing.
        (("jb .owed", "mov al,0aeh"), "out 64h,al"),
    },
    "src/builtin/dos/rdculapk.inc": {
        # An owed command: its two callers pass A7h (aux port off) or AEh (keyboard on).
        (("je .taken", "mov al,ah"), "out 64h,al"),
        # A8h: the aux port on again a second after the watch turned it off.
        (("mov al,0a8h",), "out 64h,al"),
        # The queue drain's pass: D2h, D3h or D4h from its caller, both buffers just seen
        # empty, then the data byte once the input buffer is free.
        (("jnz .busy", "mov al,bh"), "out 64h,al"),
        (("jc .cut", "mov al,bl"), "out 60h,al"),
        # ADh: the keyboard held off around 20h; every way out sends AEh.
        (("jc .fail", "mov al,0adh"), "out 64h,al"),
        # 20h: the command byte read, its reply taken only for a PC's command byte.
        (("jnz .again", "mov al,20h"), "out 64h,al"),
        # 60h and the command byte as just read, the aux interrupt bit alone changed.
        (("mov ah,al", "mov al,60h"), "out 64h,al"),
        (("jc .fail", "mov al,ah"), "out 60h,al"),
        # A8h: a pad that answered its reset and is silent is handed back with its port on.
        (("jc .busy", "mov al,0a8h"), "out 64h,al"),
    },
}
# A20 put back off at the timer interrupt (design record 0066, section 3): the output port
# written as HIMEM writes it, each write once and only after the input buffer was seen empty.
SHELL_KBC = {
    SHELL: {
        (("jnz .x", "mov al,0d1h"), "out 64h,al"),
        (("jnz .x", "mov al,0ddh"), "out 60h,al"),
        (("jnz .x", "mov al,0ffh"), "out 64h,al"),
    },
}


def compact(text):
    return re.sub(r"\s+", "", text)


def cast_operand(token, tokens):
    """Translate one C cast operand, stopping before any binary operator."""
    if token == "(":
        return "(" + " ".join(cast_expression(tokens, grouped=True)) + ")"
    if token in {"+", "-"}:
        return token + " " + cast_operand(next(tokens, ""), tokens)
    if token in C_CAST_MASKS:
        operand = cast_operand(next(tokens, ""), tokens)
        return f"({operand} & {C_CAST_MASKS[token]})"
    if token.lstrip("-").isdecimal():
        return token
    raise ValueError


def cast_expression(tokens, grouped=False):
    for token in tokens:
        if grouped and token == ")":
            return
        if token == "(" or token in C_CAST_MASKS:
            yield cast_operand(token, tokens)
        else:
            yield token
    if grouped:
        raise ValueError


def number(text, constants=None, asm=False):
    """Evaluate the small integer expression subset used for ports."""
    constants = constants or {}
    literal = (r"\$[0-9][0-9a-f_]*\b|[0-9][0-9a-z_]*\b" if asm
               else r"(?:0[xX][0-9a-fA-F]+|[0-9]+)[uUlL]*\b")
    cast = "" if asm else f"(?P<cast>{C_CAST})|"
    tokens = []
    for match in re.finditer(cast + literal + r"|[A-Za-z_]\w*|<<|\+\+|--|[()+|\-]|[^\s]", text):
        token = match[0]
        if not asm and match["cast"]:
            tokens.append(" ".join(token[1:-1].split()))
            continue
        if re.fullmatch(literal, token):
            digits = token.lower().rstrip("ul")
            if asm:
                digits = token.replace("_", "")
                prefixes = {"$": 16, "0x": 16, "0h": 16, "0b": 2, "0y": 2,
                            "0o": 8, "0q": 8, "0d": 10, "0t": 10}
                suffixes = {"h": 16, "b": 2, "y": 2, "o": 8, "q": 8, "d": 10, "t": 10}
                prefix = next((key for key in prefixes if digits.startswith(key)), "")
                prefix_digits = {2: "[01]+", 8: "[0-7]+", 10: "[0-9]+", 16: "[0-9a-f]+"}
                try:
                    if prefix and re.fullmatch(prefix_digits[prefixes[prefix]], digits[len(prefix):]):
                        value = int(digits[len(prefix):], prefixes[prefix])
                    elif digits[-1:] in suffixes:
                        value = int(digits[:-1], suffixes[digits[-1]])
                    else:
                        value = int(digits, 10)
                except ValueError:
                    return None
            elif digits.startswith("0x"):
                value = int(digits, 16)
            elif not asm and digits.startswith("0"):
                try:
                    value = int(digits, 8)
                except ValueError:
                    return None
            else:
                value = int(digits, 10)
            tokens.append(str(value))
        elif token in constants:
            tokens.append(str(constants[token]))
        elif token in {"(", ")", "+", "-", "|", "<<"}:
            tokens.append(token)
        else:
            return None

    def evaluate(node):
        if isinstance(node, ast.Constant) and type(node.value) is int:
            return node.value
        if isinstance(node, ast.UnaryOp) and type(node.op) in {ast.UAdd, ast.USub}:
            operand = evaluate(node.operand)
            return -operand if isinstance(node.op, ast.USub) else operand
        if isinstance(node, ast.BinOp) and isinstance(node.op, ast.BitAnd):
            # Only cast translation emits an ampersand.
            return evaluate(node.left) & evaluate(node.right)
        if isinstance(node, ast.BinOp) and type(node.op) in BINOPS:
            left, right = evaluate(node.left), evaluate(node.right)
            if isinstance(node.op, ast.LShift) and not 0 <= right < 64:
                raise ValueError
            return BINOPS[type(node.op)](left, right)
        raise ValueError

    try:
        expression = " ".join(tokens if asm else cast_expression(iter(tokens)))
        return evaluate(ast.parse(expression, mode="eval").body)
    except (SyntaxError, ValueError, RecursionError):
        return None


def c_constants(source):
    definitions = re.findall(r"(?m)^\s*#\s*define[ \t]+(\w+)[ \t]+([^\n]+)", source)
    definitions += re.findall(r"\bconst\s+[\w\s]+?\s+(\w+)\s*=\s*([^;]+);", source)
    for body in re.findall(r"\benum\s*(?:\w+\s*)?\{([^{}]*)\}", source):
        definitions += re.findall(r"\b(\w+)\s*=\s*([^,]+)", body)
    constants = {}
    for name, value in definitions:
        parsed = number(value)
        if name in constants and constants[name] != parsed:
            constants[name] = None
        else:
            constants[name] = parsed
    return {name: value for name, value in constants.items() if value is not None}


def arguments(source, start):
    depth = 0
    args = []
    for match in C_ARG_TOKEN.finditer(source, start):
        token = match[0]
        if token == "(":
            depth += 1
        elif token == ")" and depth:
            depth -= 1
        elif not depth:
            if token == ";":
                break
            args.append(source[start:match.start()].strip())
            if token == ")":
                return args, match.end()
            start = match.end()
    return [], start


def c_functions(source):
    for match in C_FUNCTION.finditer(source):
        depth = 1
        for brace in re.compile(r"[{}]").finditer(source, match.end()):
            depth += 1 if brace[0] == "{" else -1
            if not depth:
                yield match[1], compact(match[2]), match.end(), brace.start()
                break


def check_queue(source):
    functions = list(c_functions(source))
    for match in C_QUEUE_ELEMENT.finditer(source):
        depth = 1
        for bracket in C_BRACKET.finditer(source, match.end()):
            if bracket[0] == ";":
                break
            depth += 1 if bracket[0] == "[" else -1
            if not depth:
                break
        if depth:
            continue
        op = C_STORE_OP.match(source, bracket.end())
        if not (op or match[1]):
            continue
        array = compact(match[2])
        end = source.find(";", op.end()) if op else -1
        rhs = compact(source[op.end():end]) if op else ""
        in_put = any(name == "kq_put" and params == "u8cmd,u8data" and
                     start <= match.start() < stop for name, params, start, stop in functions)
        in_move = any(name == "kq_move" and start <= match.start() < stop
                      for name, _, start, stop in functions)
        if op and op[1] == "=" and not match[1]:
            if in_put and rhs in C_QUEUE_WORD:
                continue
            if in_move and array == "cb->kq" and rhs == "kq2[kq2_tail]":
                continue
        yield match.start(2), "unchecked queue store (expected kq_put command or kq_move copy)"


# Only these exact port primitives may contain inline OUT instructions.
C_AUX_OUT = {
    "src/dos/rdcucpu.h": (
        'outb = "out dx,al" parm [dx] [al] modify exact [];',
        'outw = "out dx,ax" parm [dx] [ax] modify exact [];',
        'outl = "out dx,eax" parm [dx] [eax] modify exact [];',
    ),
    "src/comm/rdcucomm.c": ('com_out = "out dx,al" parm [dx] [al] modify exact []',),
}
# Callback fields and wiring already covered by the port audit. Match whole
# lines and count uses of each name so the exception does not cover new wiring.
C_WRITER_REFERENCES = {
    "src/comm/rdcucomm.c": ("host.io.outb = host_out;",),
    "src/comm/rdcucomu.h": ("void (*outb)(void *ctx, unsigned port, unsigned char value);",),
    "src/dos/rdcuirq.h": (
        "void (*out8)(u32 port, u32 v);",
        "void (*out8)(u32 port, u32 v);",
        "void (*out16)(u32 port, u32 v);",
        "void (*out32)(u32 port, u32 v);",
    ),
    "src/dos/rdcuusbc.c": (
        "rdcu_hcc_irq_on, k4_off, k4_watch, k4_poll, k4_in8, k4_out8,",
        "static const struct rdcu_irq_ops irq_ops = { irq_in8, irq_in32, irq_out8, irq_out16, irq_out32, irq_vector };",
    ),
}
C_AUX = re.compile(r"^[ \t]*#\s*pragma[ \t]+aux[ \t]+((?:[^\n]*\\\n)*[^\n]*)", re.M)
C_ASM = re.compile(r"\b_{1,2}asm\b[ \t]*")
C_STRING_ASM = re.compile(
    r"\b(?:__asm__|__asm|_asm|asm)\b\s*(?:(?:__volatile__|__volatile|volatile|inline|__inline__|goto)\b\s*)*\("
)
C_ASM_TEMPLATE = re.compile(r'\s*((?:"(?:\\.|[^"\\])*"\s*)+)', re.S)
# tsv_xchg_op exchanges a register with memory. It accesses no I/O ports.
C_STRING_ASM_ALLOWED = {
    "src/dos/rdcutsv.c": ('__asm__ __volatile__("xchgl %0, %1" : "+r"(v), "+m"(*p) : : "memory");',),
}
INLINE_OUT = re.compile(r"\b(?:out[bwl]?|outs[bwdl]?)\b", re.I)
INLINE_IO = re.compile(r"\b(?:in|out)(?:s[bwd]?)?\b", re.I)
C_ASM_PORTS = {
    ("src/sound/rdcubeep.c", "speaker_beep"): {"42h", "43h", "61h"},
}
INLINE_PORT = re.compile(r"(?:out\s+([0-9a-f]+h)\s*,\s*al|in\s+al\s*,\s*([0-9a-f]+h))",
                         re.I)
OUT_BYTES = {0x6E, 0x6F, 0xE6, 0xE7, 0xEE, 0xEF}
KBC_IO_BYTES = OUT_BYTES | {0xE4, 0xE5}


BYTE_WIDTH = dict(zip(("db", "dw", "dd", "dq", "dt", "do", "dy", "dz"),
                      (1, 2, 4, 8, 10, 16, 32, 64)))
BYTE_OP = r"d[bwdqtoyz]|res[bwdqtoyz]|incbin|times|alignb?"
BYTE_OP_RE = re.compile(BYTE_OP)
BYTE_DIRECTIVE = re.compile(r"\b(" + BYTE_OP + r")\b[ \t]*(.*)")
REPEATED_BYTES = re.compile(r"(.+?)\s+(" + BYTE_OP + r")\s+(.*)", re.I)
# Account for the shell's symbolic and text data directives individually.
# Its flat image interleaves code and data.
SHELL_DATA = (
    'dw strategy',
    'dw interrupt',
    "db 'rdcusb '",
    'rm_target       dw rm_real',
    'gdtr            dw gdt_end - gdt - 1',
    'pm_idtr         dw 32 * 8 - 1',
    "exc_text        db drvname, ' core exception (vector, error/eip, ..., cr2): ', 0",
    "t13_ti  db 't13+ n=', 0",
    "t13_to  db 't13- n=', 0",
    "t13_ta  db ' ax=', 0",
    "t13_td  db ' dx=', 0",
    "t13_tc  db ' at=', 0",
    "t13_tss db ' ss=', 0",
    "t13_tf  db ' fl=', 0",
    "msg_banner      db banner, 13, 10, '$'",
    "msg_no386       db drvname, ': 386 or later required', 13, 10, '$'",
    "msg_noroom      db drvname, ': not loaded, too little upper memory: use device= on this line,', 13, 10",
    "db 'or noems on the line of jemm386', 13, 10, '$'",
    # The rest of the interrupt's stack, behind INIT's first question.
    'times 1024 - ($ - irq_stack) db 0',
    "msg_noxms       db drvname, ': xms driver (himem.sys) not loaded', 13, 10, '$'",
    "msg_noemb       db drvname, ': cannot allocate extended memory', 13, 10, '$'",
    "msg_nofile      db drvname, ': cannot read $'",
    "msg_badfile     db drvname, ': ', corefile, ' is invalid', 13, 10, '$'",
    "msg_v86         db drvname, ': v86 mode without vcpi server, core disabled', 13, 10, '$'",
    "msg_units1      db drvname, ': drives $'",
    "msg_units2      db ':$'",
    "msg_nounits     db drvname, ': no drive letters assigned', 13, 10, '$'",
    "msg_crlf        db 13, 10, '$'",
    'corename        db corefile, 0',
    'p_params_magic  dd rdcu_params_magic',
    "db 'notb', 0",
    "db 'notbpcie', 0",
    "db 'notbusb', 0",
    "db 'pcihp', 0",
    "db 'nohid', 0",
    "db 'nomsc', 0",
    "db 'nokbc', 0",
    "db 'noxhci', 0",
    "db 'noehci', 0",
    "db 'noohci', 0",
    "db 'nouhci', 0",
    "db 'noroute', 0",
    "db 'com1', 0",
    "db 'v', 0",
    "db 'd', 0",
    "db 's', 0",
    'ibuf            dw initbuf',
    'drvname         db drvname, 0',
    'times rdcu_test_pad db 0',
    # INI flag table entry: option mask and NUL-terminated switch name.
    'dd %1',
    'db %str(%2), 0',
    # ini_mark's row offset, read by its routine, which returns past it.
    'dw %1 * ini_row_size',
    # Pad the unshared part of settbuf in each API branch.
    'times sett_max - sett_mbr_share - ($ - settbuf) db 0',
    'times sett_max - sett_mbr_share - ($ - settbuf) db 0',
    # The CODE backup must fit between the INIT workspace and mbrbuf.
    'times -((mbrbuf - ini_workspace_end < s14_code_bytes) & 1) db 0',
    'times 512 db 0',
    # Guard the CODE backup and template boundaries of the shared span.
    'times -((mbrbuf - settbuf < s14_code_bytes) & 1) db 0',
    'times -((sett_max - sett_mbr_share < 1024) & 1) db 0',
    'times -((bd_save + 512 > mbrbuf) & 1) db 0',
    # The boot summary's buffer in settbuf, past bd_save (record 0002, section 4.50).
    'times -((sum_buf + sum_max > mbrbuf) & 1) db 0',
    'times -((settbuf + sett_max > s14_code_template) & 1) db 0',
    'times 8 * 512 - (ser_rx + ser_tx) - ($ - mbrbuf) db 0',
    's14_code_ptr    dw 0, 0',
    's14_code_ready  db 0',
    'times 8 * 512 - ($ - mbrbuf) db 0',
    # Zeros that fill the settings workspace in tests/dos-host/initroom.py's build only.
    'times rdcu_test_wspad db 0',
    # Guard the INIT room reserved for serial ports and the 64 KB shell limit.
    'times -((initbuf - $$ > 65536 - 256) & (ser_n = 2)) db 0',
    'times -((initbuf - $$ >= 10000h) & 1) db 0',
    "db 'rdcu dos identity', 0",
    'dd rdcu_contract',
    'db rdcu_pin_bytes, rdcu_image_package_bytes',
)


def check_bytes(op, args, constants=None, strict=False):
    repeats = 1
    if op == "times":
        repeat = REPEATED_BYTES.fullmatch(args)
        if not repeat:
            return "unaccounted byte-emitting directive" if strict else None
        repeats = number(repeat[1], constants, asm=True)
        op, args = repeat[2], repeat[3]
    if op == "align" and args.strip() in {"4", "8", "16"} and repeats == 1:
        return None
    if op not in BYTE_WIDTH:
        return "unaccounted byte-emitting directive" if strict else None
    width = BYTE_WIDTH[op]
    emitted = bytearray()
    unknown = repeats is None
    for arg in args.split(","):
        value = number(arg.strip().lower(), constants, asm=True)
        if value is None:
            unknown = True
            continue
        emitted.extend((value % (1 << (8 * width))).to_bytes(width, "little"))
    # Two copies suffice to check the boundary between repetitions.
    if repeats is None or repeats > 1:
        emitted *= 2
    out_opcode = (strict or op == "db") and OUT_BYTES.intersection(emitted)
    kbc_opcode = any(byte in KBC_IO_BYTES and port in KBC_PORTS
                     for byte, port in zip(emitted, emitted[1:]))
    if repeats != 0 and (out_opcode or kbc_opcode):
        return f"{op}-encoded OUT opcode"
    if strict and unknown:
        return "unaccounted byte-emitting directive"
    return None


def asm_escape(match):
    if match["hex"]:
        return chr(int(match["hex"], 16) & 0xFF)
    if match["octal"]:
        return chr(int(match["octal"], 8) & 0xFF)
    char = match["char"]
    return " " if char in "abfnrtv" else char


def check_inline_asm(path, source, code):
    allowed = Counter(C_AUX_OUT.get(path, ()))
    for match in C_AUX.finditer(code):
        body = source[match.start(1):match.end(1)]
        # Watcom accepts strings of instructions and integer opcode bytes.
        for token in re.finditer(r'"([^"\n]*)"|\b(?:0[xX][0-9a-fA-F]+|[0-9]+)\b',
                                 body):
            if token[1] is None:
                is_out = number(token[0]) in OUT_BYTES
            else:
                directive = BYTE_DIRECTIVE.search(token[1].lower())
                is_out = INLINE_OUT.search(token[1]) or (
                    directive and check_bytes(*directive.groups()))
            if is_out:
                signature = " ".join(body.replace("\\\n", " ").split())
                if allowed[signature]:
                    allowed[signature] -= 1
                else:
                    yield match.start(1) + token.start(), "unchecked #pragma aux output"

    allowed = Counter(C_STRING_ASM_ALLOWED.get(path, ()))
    string_asm_starts = set()
    for match in C_STRING_ASM.finditer(code):
        template = C_ASM_TEMPLATE.match(source, match.end())
        if not template:
            continue
        string_asm_starts.add(match.start())
        end = source.find(";", template.end())
        signature = source[match.start():end + 1]
        if allowed[signature]:
            allowed[signature] -= 1
            continue
        strings = C_NONCODE.finditer(template[1])
        instructions = "".join(token[0][1:-1].replace("\\\n", "") for token in strings)
        # Decode C escapes that can spell an instruction or a separator.
        instructions = re.sub(
            r"\\(?:x(?P<hex>[0-9a-fA-F]+)|(?P<octal>[0-7]{1,3})|(?P<char>.))",
            asm_escape, instructions, flags=re.S)
        if INLINE_OUT.search(instructions):
            yield match.start(), "unchecked string inline assembly output"

    asm_ports = [(start, end, C_ASM_PORTS[(path, name)])
                 for name, _, start, end in c_functions(code)
                 if (path, name) in C_ASM_PORTS]
    for match in C_ASM.finditer(code):
        if match.start() in string_asm_starts:
            continue
        start = match.end()
        block = re.match(r"\s*\{([^}]*)\}", code[start:])
        if block:
            start += block.start(1)
            body = block[1]
        else:
            body = code[start:].split("\n", 1)[0]
        ports = next((ports for first, last, ports in asm_ports
                      if block and first <= start and start + len(body) < last), None)
        for line in body.splitlines(keepends=True):
            instruction = line.split(";", 1)[0]
            out = INLINE_OUT.search(instruction)
            directive = BYTE_DIRECTIVE.search(instruction.lower())
            io = INLINE_IO.search(instruction) if ports else None
            if io:
                literal = INLINE_PORT.fullmatch(instruction[io.start():].strip())
                if not literal or (literal[1] or literal[2]).lower() not in ports:
                    yield start + io.start(), "unchecked speaker inline assembly port"
            elif out:
                yield start + out.start(), "unchecked inline assembly output"
            elif directive:
                problem = check_bytes(*directive.groups(), strict=ports is not None)
                if problem:
                    yield start + directive.start(), problem
            start += len(line)


def scan_c(path, source):
    code = C_NONCODE.sub(lambda m: re.sub(r"[^\n]", " ", m[0]), source)
    # Keep instruction strings for inline assembly, while masking comments.
    aux_source = C_NONCODE.sub(
        lambda m: re.sub(r"[^\n]", " ", m[0]) if m[0].startswith("/") else m[0], source)
    yield from check_inline_asm(path, aux_source, code)
    references = C_WRITER_REFERENCES.get(path, ())
    references += tuple("#pragma aux " + body for body in C_AUX_OUT.get(path, ()))
    allowed_refs = Counter((line, name[0]) for line in references for name in C_WRITER.finditer(line))
    source = code
    constants = c_constants(source)
    indirect = Counter(C_INDIRECT.get(path, ()))
    named = Counter(C_KBC.get(path, ()))
    queued = Counter(C_QUEUED.get(path, ()))
    calls = list(C_CALL.finditer(source))
    call_starts = {match.start(2) for match in calls if match[2]}
    for writer in C_WRITER.finditer(source):
        if writer.start() in call_starts:
            continue
        start = source.rfind("\n", 0, writer.start()) + 1
        end = source.find("\n", writer.end())
        line = aux_source[start:end if end >= 0 else len(source)].strip()
        key = (line, writer[0])
        if allowed_refs[key]:
            allowed_refs[key] -= 1
        else:
            yield writer.start(), f"{writer[0]}: unchecked port-writer reference"
    drain = data = uart = None
    if path == "src/comm/rdcucomm.c":
        forward = UART_FORWARD.search(source)
        if forward:
            uart = forward.start("write")
    if path == QUEUE:
        yield from check_queue(source)
        for name, _, start, end in c_functions(source):
            if name == "kq_drain":
                load = C_DRAIN_LOAD.search(source, start, end)
                if not load:
                    yield start - 1, "unchecked queue drain load"
                else:
                    write = C_DRAIN_WRITE.match(source, load.end(), end)
                    if write:
                        drain = load.end()
                        ready = C_DRAIN_DATA.match(source, write.end(), end)
                        if ready:
                            data = ready.start("write")
                    else:
                        yield load.start(), "unchecked queue drain command write"
    for match in calls:
        name = match[1] or match[2]
        line_start = source.rfind("\n", 0, match.start()) + 1
        prefix = source[line_start:match.start()]
        if re.fullmatch(r"\s*#\s*define\s+", prefix):
            continue
        args, end = arguments(source, match.end())
        if (not match[1] and C_SIGNATURE.search(source, max(0, match.start() - 128), match.start())
                and args and all(C_PARAM.fullmatch(arg) for arg in args)
                and re.match(r"\s*[;{]", source[end:])):
            continue
        if name == "kq_put":
            if match[1]:
                yield match.start(), "parenthesized kq_put call"
            elif queued[key := tuple(compact(arg) for arg in args)]:
                queued[key] -= 1
            elif len(args) != 2 or not re.fullmatch(r"0x[dD][23]", args[0]):
                yield match.start(), "kq_put needs a literal D2h or D3h command"
            continue
        port = number(args[-2], constants) if len(args) in {2, 3} else None
        if port is None:
            key = (name, *(compact(arg) for arg in args))
            if match.start() == uart:
                continue
            if indirect[key]:
                indirect[key] -= 1
            else:
                yield match.start(), f"{name}: unresolved port operand"
        elif port & 0xFFFF == 0x60:
            if match.start() != data:
                yield match.start(), f"{name}: unchecked data write to port 60h"
        elif port & 0xFFFF == 0x64:
            command = number(args[-1], constants)
            key = (name, *(compact(arg) for arg in args))
            if named[key]:
                named[key] -= 1
            elif match.start() != drain and (command is None or command & 0xFF not in SAFE_COMMANDS):
                yield match.start(), f"{name}: unchecked command write to port 64h"


ASM_OP = re.compile(
    r"(?:" + BYTE_OP + r"|out|outs[bwd]?|rep(?:ne|e|nz|z)?|in|ins[bwd]?|mov\w*|lea|xchg|xadd|"
    r"call\w*|j\w+|ret\w*|iret\w*|loop\w*|int\w*|"
    r"add|sub|adc|sbb|and|or|xor|not|neg|inc|dec|sh[lr]|sa[lr]|"
    r"cmp|test|push\w*|pop\w*|mul|imul|div|idiv|"
    r"nop|cli|sti|clc|stc|cmc|lahf|sahf|cbw|cwde|cwd|cdq|cpuid|"
    r"xlat\w*|rdtsc\w*|rdmsr|xgetbv|lods[bwd]?)"
)


def asm_instruction(code, indented):
    """Strip explicit and colonless NASM labels."""
    label = ASM_LABEL.fullmatch(code)
    if label:
        return True, label[2]
    first, *rest = code.split(None, 1)
    if not ASM_OP.fullmatch(first):
        if not rest or not indented or ASM_OP.fullmatch(rest[0].split(None, 1)[0]):
            return True, rest[0] if rest else ""
    return False, code


def scan_asm(path, source):
    constants = {}
    indirect = Counter(ASM_INDIRECT.get(path, ()))
    named = set(BUILTIN_KBC.get(path, ())) | SHELL_KBC.get(path, set())
    dx = al = None
    previous = []
    queue_writer_seen = False
    data_writer_seen = False
    shell_data = Counter(compact(line) for line in SHELL_DATA)
    in_drain = False
    recent = []
    ready = ("out64h,al", "movcx,4000", ".w:inal,64h",
             "testal,02h", "loopnz.w", "jnz.x", "moval,ah")
    offset = 0
    for line in source.splitlines(keepends=True):
        code = line.split(";", 1)[0].strip().lower()
        constant = ASM_CONSTANT.fullmatch(code)
        if constant:
            value = number(constant[3], constants, asm=True)
            if value is not None:
                constants[constant[1] or constant[2]] = value
        elif code and not code.startswith(("%", "[")):
            label, instruction = asm_instruction(code, line[0].isspace())
            if label and not code.startswith("."):
                in_drain = code == "kq_drain:"
                recent.clear()
            if label:
                dx = al = None
                previous.clear()
            op, _, args = instruction.partition(" ")
            if "\t" in op:
                op, *rest = instruction.split(None, 1)
                args = rest[0] if rest else ""
            if op in {"rep", "repe", "repz", "repne", "repnz"}:
                op, *rest = args.split(None, 1)
                args = rest[0] if rest else ""
            raw_args = args
            args = compact(args)
            dest, _, value = args.partition(",")
            normalized = f"{op} {args}".rstrip()
            if BYTE_OP_RE.fullmatch(op):
                key = compact(code)
                strict = path == SHELL and not shell_data[key]
                if shell_data[key]:
                    shell_data[key] -= 1
                problem = check_bytes(op, raw_args, constants, strict)
                if problem:
                    yield offset, problem
            if op == "out":
                port = dx if dest == "dx" else number(dest, constants, asm=True)
                key = (previous[-1] if previous else "", normalized)
                if port is None:
                    if dest == "dx" and indirect[key]:
                        indirect[key] -= 1
                    else:
                        yield offset, "out: unresolved port operand"
                elif port == 0x60:
                    if (path == SHELL and in_drain and not data_writer_seen
                            and normalized == "out 60h,al" and tuple(recent) == ready
                            and queue_writer_seen):
                        data_writer_seen = True
                    elif (tuple(previous), normalized) in named:
                        named.remove((tuple(previous), normalized))
                    else:
                        yield offset, "out: unchecked data write to port 60h"
                elif port == 0x64:
                    if (path == SHELL and not queue_writer_seen and dest != "dx"
                            and value == "al" and tuple(previous) == ASM_DRAIN):
                        queue_writer_seen = True
                    elif (tuple(previous), normalized) in named:
                        named.remove((tuple(previous), normalized))
                    elif value != "al" or al not in SAFE_COMMANDS:
                        yield offset, "out: unchecked command write to port 64h"
            elif re.fullmatch(r"outs[bwd]?", op):
                if dx is None or dx in KBC_PORTS:
                    yield offset, "outs: DX may address port 60h or 64h"

            if op.startswith(("j", "call", "ret", "iret", "loop", "int")):
                dx = al = None
                previous.clear()
            elif op == "mov":
                literal = number(value, constants, asm=True)
                if dest in {"dx", "edx"}:
                    dx = literal & 0xFFFF if literal is not None else None
                elif dest in {"dh", "dl"}:
                    dx = None
                elif dest in {"al", "ax", "eax"}:
                    plain = value in constants or re.fullmatch(r"(?:0x[0-9a-f]+|[0-9][0-9a-f]*h|[0-9]+)", value)
                    al = literal & 0xFF if plain and literal is not None else None
            elif op and op not in {"out", "outs", "outsb", "outsw", "outsd",
                                   "cmp", "test", "push", "pushf", "pushad", "nop", "cli", "sti",
                                   "clc", "stc", "cmc", "sahf"}:
                # Unknown or implicit register writes cannot preserve a proof.
                al = None
                if (dest in {"dx", "edx", "dl", "dh"} or
                        (op in {"xchg", "xadd"} and value in {"dx", "edx", "dl", "dh"}) or
                        op in {"popa", "popad", "mul", "imul", "div", "idiv", "cwd", "cdq", "cpuid",
                               "rdtsc", "rdtscp", "rdmsr", "xgetbv"}):
                    dx = None
            if op:
                previous = (previous + [normalized])[-2:]
                if in_drain:
                    recent = (recent + [compact(code)])[-len(ready):]
        offset += len(line)


def scan(sources):
    for path, source in sources.items():
        checker = scan_c if Path(path).suffix.lower() in C_SUFFIXES else scan_asm
        for offset, problem in checker(path, source):
            yield f"{path}:{source.count(chr(10), 0, offset) + 1}: {problem}"


def read_sources(root):
    directory = root / "src"
    if not directory.is_dir():
        raise ValueError("no src directory")
    return {
        path.relative_to(root).as_posix(): path.read_text(encoding="ascii")
        for path in sorted(directory.rglob("*"))
        if path.is_file() and path.suffix.lower() in C_SUFFIXES | ASM_SUFFIXES
    }


def self_test():
    c_path = "src/dos/other.c"
    asm_path = "src/dos/other.asm"
    queue = (
        "static void kq_move(void) {\n"
        "    cb->kq[cb->kq_head] = kq2[kq2_tail];\n"
        "}\n"
        "static void kq_put(u8 cmd, u8 data) {\n"
        "    cb->kq[cb->kq_head] = (u16)(((u16)cmd << 8) | data);\n"
        "    kq2[kq2_head] = (u16)(((u16)cmd << 8) | data);\n"
        "}\n"
        "static void kq_drain(void) {\n"
        "    e = cb->kq[cb->kq_tail];\n"
        "    outb(0x64, (u8)(e >> 8));\n"
        "    for (i = 0; i < 10000 && (inb(0x64) & 0x02); i++) ;\n"
        "    if (i == 10000) return;\n"
        "    outb(0x60, (u8)e);\n"
        "}\n"
        "kq_put(0xD2, key);\n"
        "kq_put(0xd3, aux);\n"
    )
    shell = ("kq_drain:\n"
             "mov ax, [ cs : cb + CB_KQ + bx ]\nxchg al , ah\n"
             "out 64h , al\nmov cx, 4000\n.w: in al, 64h\ntest al, 02h\n"
             "loopnz .w\njnz .x\nmov al, ah\nout 60h, al\n")
    identity = ("    db 'RDCU DOS identity', 0\n"
                "    dd RDCU_CONTRACT\n"
                "core_identity:\n"
                "    db RDCU_PIN_BYTES, RDCU_IMAGE_PACKAGE_BYTES\n"
                "core_identity_end:\n")
    settings_padding = "    times SETT_MAX - SETT_MBR_SHARE - ($ - settbuf) db 0\n"
    settings_layout = (
        "%macro ini_flag 2\n"
        "    dd %1\n"
        "    db %str(%2), 0\n"
        "%endmacro\n"
        "%if RDCU_API_V09\n"
        + settings_padding
        + "    times -((mbrbuf - ini_workspace_end < S14_CODE_BYTES) & 1) db 0\n"
        "%else\n"
        + settings_padding
        + "%endif\n"
        "    times -((mbrbuf - settbuf < S14_CODE_BYTES) & 1) db 0\n"
        "    times -((initbuf - $$ > 65536 - 256) & (SER_N = 2)) db 0\n"
        "    times -((initbuf - $$ >= 10000h) & 1) db 0 ; INIT must fit\n"
    )
    speaker_path = "src/sound/rdcubeep.c"
    speaker = ("static void speaker_beep(void) {\n"
               "    _asm {\n"
               "        out 43h, al\n"
               "        in al, 42h\n"
               "        out 61h, al\n"
               "    }\n"
               "}\n")
    speaker_port = "unchecked speaker inline assembly port"
    command = "unchecked command write to port 64h"
    unresolved = "unresolved port operand"
    store = "unchecked queue store"
    data = "unchecked data write to port 60h"
    a20 = "jnz .x\nmov al, 0D1h\nout 64h, al\njnz .x\nmov al, 0DDh\nout 60h, al\njnz .x\nmov al, 0FFh\nout 64h, al\n"
    uart = ("static void host_out(void *ctx, unsigned port, unsigned char value) {\n"
            "    (void)ctx;\n    com_out(port, value);\n}\n")
    cases = [
        (QUEUE, queue, None),
        (SHELL, shell, None),
        (SHELL, shell + identity, None),
        (SHELL, settings_layout, None),
        (SHELL, settings_layout + settings_padding, (14, "unaccounted byte-emitting directive")),
        (SHELL, settings_layout.replace("dd %1", "dd %2"),
         (2, "unaccounted byte-emitting directive")),
        (SHELL, settings_layout.replace(">= 10000h", "> 10000h"),
         (13, "unaccounted byte-emitting directive")),
        (SHELL, settings_layout.replace("db 0\n", "db 0e6h, 64h\n", 1),
         (6, "db-encoded OUT opcode")),
        (SHELL, shell + "    db 0e6h, 64h\n" + identity, (12, "db-encoded OUT opcode")),
        (SHELL, identity.replace("DOS identity", "DOS identifier"),
         (1, "unaccounted byte-emitting directive")),
        (SHELL, identity.replace("RDCU_CONTRACT", "RDCU_OTHER_CONTRACT"),
         (2, "unaccounted byte-emitting directive")),
        (SHELL, identity.replace("RDCU_IMAGE_PACKAGE_BYTES", "RDCU_OTHER_PACKAGE_BYTES"),
         (4, "unaccounted byte-emitting directive")),
        (speaker_path, speaker, None),
        (speaker_path, speaker.replace("    }", "        out 64h, al\n    }"), (6, speaker_port)),
        (speaker_path, speaker.replace("in al, 42h", "in al, 64h"), (4, speaker_port)),
        (speaker_path, speaker.replace("in al, 42h", "in al, dx"), (4, speaker_port)),
        (speaker_path, speaker.replace("speaker_beep", "other"), (3, "unchecked inline assembly output")),
        (c_path, "outp(100, 0xFE);", None),
        (c_path, "outp((u8)0x164, 0x20);", (1, "outp: " + command)),
        ("src/builtin/vxd/rdculavh.c", "outb(0x64, command);\noutb(0x64, command);", (2, "outb: " + command)),
        (c_path, "outb(0x64, command);", (1, "outb: " + command)),
        (c_path, "outp((unsigned char)0x164, 0x20);", (1, "outp: " + command)),
        (c_path, "outp((u16)0x64, 0x20);", (1, "outp: " + command)),
        (c_path, "outp((u16)0x70, 0x20);", None),
        (c_path, "outp((short)0x70, 0x20);", (1, "outp: " + unresolved)),
        (c_path, "#define PORT ((BYTE)(0x160 + 4))\noutp(PORT, 0x20);", (2, "outp: " + command)),
        (c_path, "outp((u8)0x160 + 0x104, 0x20);", None),
        (c_path, "outp(0x32 << (WORD)(unsigned long)0x100010001, 0x20);",
         (1, "outp: " + command)),
        (c_path, "outb(0x64, 0x1FE);", None),
        (c_path, "outb(96, 0x20); outb(0x60, cmd); outb(0x640, 0x20);", (1, data)),
        (c_path, "outb((0x80 | 0x20) - (1 << 6), cmd);", (1, data)),
        (c_path, "#define DATA 96\noutb(DATA, val);", (2, data)),
        (c_path, "#define SEND outp\nSEND(0x64, 0x20);", (1, "outp: unchecked port-writer reference")),
        (c_path, "typedef void (*W)(int, int);\nW w = outb; w(0x64,0xD1);",
         (2, "outb: unchecked port-writer reference")),
        (c_path, "#define W (outb)\nW(0x64, 0xD1);", (1, "outb: unchecked port-writer reference")),
        (c_path, "W w = &outb;", (1, "outb: unchecked port-writer reference")),
        (c_path, "register_writer(outw);", (1, "outw: unchecked port-writer reference")),
        (c_path, '(outl)(0x64, 0xD1);', (1, "outl: unchecked port-writer reference")),
        (QUEUE, queue.replace("(u8)e);", "e);"), (13, data)),
        (QUEUE, queue.replace("if (i == 10000) return;", "if (i == 9999) return;"), (13, data)),
        (SHELL, shell + "out 60h, al\n", (12, data)),
        (SHELL, a20, None),
        (SHELL, a20 + a20, (12, command)),
        (SHELL, a20.replace("0DDh", "0DCh"), (6, data)),
        (SHELL, a20.replace("0D1h", "0D0h"), (3, command)),
        (SHELL, a20.replace("jnz .x", "nop"), (3, command)),
        (asm_path, a20, (3, command)),
        (SHELL, shell.replace("mov al, ah", "mov al, bh"), (11, data)),
        (SHELL, shell.replace("jnz .x", "nop"), (11, data)),
        (SHELL, "nop\ntimes 1 db 0e6h,64h", (2, "db-encoded OUT opcode")),
        (SHELL, "nop\ndw 60e7h", (2, "dw-encoded OUT opcode")),
        (SHELL, "nop\ndb 11100100b, 140q", (2, "db-encoded OUT opcode")),
        (SHELL, "nop\ndb $0e5, 0x64", (2, "db-encoded OUT opcode")),
        (SHELL, "nop\nraw: dd unknown", (2, "unaccounted byte-emitting directive")),
        (SHELL, "nop\nraw incbin 'blob'", (2, "unaccounted byte-emitting directive")),
        (speaker_path, speaker.replace("    }", "        db -26, 64h\n    }"),
         (6, "db-encoded OUT opcode")),
        (speaker_path, speaker.replace("    }", "        dw unknown\n    }"),
         (6, "unaccounted byte-emitting directive")),
        (c_path, '/* outb(100, 0x20); */ const char *s = "kq_put(0x60, x)";', None),
        (c_path, "#if 0\noutb(0x64, 0x20);\n#endif", (2, command)),
        (c_path, "static void kq_put(u8 cmd, u8 data);", None),
        (c_path, "static void kq_put(u8, u8);", None),
        (c_path, "kq_put(/* inject */ 0xD3, x);", None),
        (c_path, "( kq_put ) (0x60, x);", (1, "parenthesized kq_put")),
        (c_path, "kq_put(command, x);", (1, "literal D2h or D3h")),
        (c_path, "kq_put(0xD2 + offset, x);", (1, "literal D2h or D3h")),
        ("src/builtin/dos/rdculapd.c", "kq_put(KY_OURS, byte);", None),
        ("src/builtin/dos/rdculapd.c", "kq_put(KY_OURS, byte);\nkq_put(KY_OURS, byte);",
         (2, "literal D2h or D3h")),
        ("src/builtin/dos/rdculapd.c", "kq_put(KY_OURS, 0x60);", (1, "literal D2h or D3h")),
        (c_path, "kq_put(KY_OURS, byte);", (1, "literal D2h or D3h")),
        ("src/include/kbd.h", "#define READ() outb(0x64, 0x20)", (1, command)),
        (c_path, "bus->out8(100,\n /* command */ (u8)(0xA7));", (1, command)),
        (c_path, "io.outb(io.ctx, (u16)100, 0x20);", (1, command)),
        (c_path, "outb(0x64, (0xD2) - 2);", (1, command)),
        (c_path, "outb(0x60 + 4, 0x20);", (1, command)),
        (c_path, "outb((0x60 | (1 << 2)), 0x20);", (1, command)),
        (c_path, "outb(104 - 4, 0x20);", (1, command)),
        (c_path, "#define KBC_PORT 0x64\noutb(KBC_PORT, 0x20);", (2, command)),
        (c_path, "enum ports { A = 96, B = 100 };\noutb(B, 0x20);", (2, command)),
        (c_path, "static const unsigned int p = 0x64;\noutb(p, 0x20);", (2, command)),
        (c_path, "io.outb(io.ctx, p + 4, val);", (1, "outb: " + unresolved)),
        (c_path, "outw(25 * 4, 0x20);", (1, "outw: " + unresolved)),
        (asm_path, "; mov al, 20h\n; out 64h, al", None),
        (asm_path, "mov dx, 64h\nmov al, 0d3h\nout dx, al", None),
        (asm_path, "mov dx, 64h\nmov dx, 70h\nmov al, 20h\nout dx, al", None),
        (asm_path, "mov al, 0d2h\nmov ah, 0\nout 064h, al", None),
        (asm_path, "again out 60h, al", (1, data)),
        (asm_path, "mov dx, 60h\nout dx, al", (2, data)),
        (asm_path, "mov dx, 70h\nrep outsb\noutsw", None),
        (asm_path, "mov al, 20h\nagain: out 064h, al", (2, command)),
        (asm_path, "mov dx, 64h\nmov al, 20h\nagain out dx, al", (3, unresolved)),
        (asm_path, "mov dx, 70h\nagain:\nmov al, 20h\nout dx, al", (4, unresolved)),
        (asm_path, "mov dx, 70h\nagain\nmov al, 20h\nout dx, al", (4, unresolved)),
        (asm_path, "PORT equ 64h\nmov dx, PORT\nmov ax, 0d0h\nout dx, al", (4, command)),
        (asm_path, "%define PORT 100\nmov dx, PORT\nmov al, 0d1h\nout dx, al", (4, command)),
        (asm_path, "mov dl, 64h\nmov dh, 0\nout dx, al", (3, unresolved)),
        (asm_path, "mov dx, 70h\nmov dl, 64h\nout dx, al", (3, unresolved)),
        (asm_path, "out 60h+4, al", (1, command)),
        (asm_path, "out 70h-10h, al", (1, data)),
        (asm_path, "out 60h+unknown, al", (1, unresolved)),
        (asm_path, "mov ax, 0d0h+2\nout 64h, al", (2, command)),
        (asm_path, "rep\toutsb", (1, "DX may address port 60h or 64h")),
    ]
    cases += [
        ("src/comm/rdcucomm.c", uart, None),
        ("src/comm/rdcucomm.c", uart + "com_out(port, value);", (5, unresolved)),
        ("src/comm/rdcucomm.c", uart.replace("port, value);", "0x60, v);"), (3, data)),
        ("src/comm/rdcucomm.c", "com_out(0x64, 0x20);", (1, command)),
        ("src/comm/rdcucomm.c", '#pragma aux com_out = "out dx,al" parm [dx] [al] modify exact []', None),
        ("src/comm/rdcucomm.c", '#pragma aux com_out = "out 64h,al"', (1, "unchecked #pragma aux output")),
        (c_path, '#pragma aux emit = "mov dx,64h" "rep outsb"', (1, "unchecked #pragma aux output")),
        (c_path, '#pragma aux emit = ' + chr(92) + '\n  "out 64h,al"', (2, "unchecked #pragma aux output")),
        (c_path, '#pragma aux emit = "db 0E6h,64h"', (1, "unchecked #pragma aux output")),
        (c_path, '#pragma aux emit = 0xe6 0x64', (1, "unchecked #pragma aux output")),
        (c_path, '#pragma aux pause = "db 0F3h,90h"', None),
        (c_path, '_asm {\n mov dx,64h\n out dx,al\n}', (3, "unchecked inline assembly output")),
        (c_path, '__asm {\n rep outsw\n}', (2, "unchecked inline assembly output")),
        (c_path, '__asm out 64h,al', (1, "unchecked inline assembly output")),
        (c_path, '__asm { db 0E6h,64h }', (1, "db-encoded OUT opcode")),
        (c_path, '_asm { nop /* out 64h,al */ }', None),
        (asm_path, '; db 0E6h,64h\n db 0F3h,90h', None),
    ]
    comm_path = "src/comm/rdcucomm.c"
    wiring = "host.io.outb = host_out;"
    cases += [
        (comm_path, wiring, None),
        (comm_path, wiring + "\n" + wiring, (2, "outb: unchecked port-writer reference")),
    ]
    vxd_path = "src/vxd/rdcuvsvc.c"
    writers = ("outb", "outw", "outl")
    forwards = "".join(f"{name}((u16)port, value);\n" for name in writers)
    cases.append((vxd_path, forwards, None))
    for line, name in enumerate(writers, 1):
        call = f"{name}((u16)port, value);"
        problem = f"{name}: {unresolved}"
        cases += [
            (vxd_path, forwards + call, (4, problem)),
            (vxd_path, forwards.replace(call, f"{name}((u16)(port + 1), value);"), (line, problem)),
            (vxd_path, forwards.replace(call, f"{name}((u16)port, value + 1);"), (line, problem)),
        ]
    tsv_path = "src/dos/rdcutsv.c"
    exchange = C_STRING_ASM_ALLOWED[tsv_path][0]
    string_output = "unchecked string inline assembly output"
    cases += [
        (tsv_path, exchange, None),
        (tsv_path, exchange + '\n__asm__("outb %%al, $0x64");', (2, string_output)),
        (c_path, '__asm__("outb %%al, $0x64");', (1, string_output)),
        (c_path, 'asm("out %%al, $0x64");', (1, string_output)),
        (c_path, 'asm volatile(\n"outw %%ax, %%dx");', (1, string_output)),
        (c_path, '__asm__ __volatile__("out" /* join */ "l %%eax, %%dx");', (1, string_output)),
        (c_path, r'asm("nop\n\157utsb");', (1, string_output)),
        (c_path, 'const char *s = "asm(outb)";', None),
    ]
    for opcode in ("0E6h,64h", "0xe7,100", "0EEh", "0EFh", "6Eh", "0F3h,6Fh"):
        cases.append((asm_path, f"nop\nbytes: db {opcode}", (2, "db-encoded OUT opcode")))
    for name in ("outportb", "com_out", "outb", "outw", "outl", "outp", "outpw", "outpd", "out8", "out16", "out32",
                 "RdcuSvcIoOut8", "RdcuSvcIoOut16", "RdcuSvcIoOut32",
                 "irq_out8", "irq_out16", "irq_out32", "k4_out8", "pit_outb", "rtc_outb"):
        cases.append((c_path, f"{name}(100, 0x20);", (1, f"{name}: {command}")))
        cases.append((c_path, f"{name}(96, 0x20);", (1, f"{name}: {data}")))
        cases.append((c_path, f"{name}(p, 0x20);", (1, f"{name}: {unresolved}")))
    for mnemonic in ("outs", "outsb", "outsw", "outsd", "rep outsb", "rep outsw", "rep outsd"):
        for port in ("60h", "064h"):
            cases.append((asm_path, f"mov dx, {port}\n{mnemonic}",
                          (2, "DX may address port 60h or 64h")))
    for instruction in ("mov al, bl", "mov ax, bx", "mov eax, ebx", "inc ah",
                        "xchg bl, al", "xchg bl, ah", "lahf", "pop ax"):
        cases.append((asm_path, f"mov al, 0d2h\n{instruction}\nout 64h, al", (3, command)))
    for boundary in ("call some_func", "jmp label", "jnz label", "ret", "label:", "label nop", "label xor bx, bx"):
        cases.append((asm_path, f"mov al, 0d2h\n{boundary}\nout 64h, al", (3, command)))
        cases.append((asm_path, f"mov dx, 70h\n{boundary}\nout dx, al", (3, unresolved)))
    for forbidden in (0x20, 0x60, 0xD0, 0xD1, 0xA7, 0xA8, 0xAD, 0xAE):
        cases += [
            (c_path, f"outp(100, 0x{forbidden:02X});", (1, command)),
            (asm_path, f"mov al, 0{forbidden:02X}h\nout 64h, al", (2, command)),
            (c_path, f"kq_put(0x{forbidden:02X}, x);", (1, "literal D2h or D3h")),
        ]

    mutations = [
        ("cb->kq[cb->kq_head] = kq2[kq2_tail];", "cb->kq[cb->kq_head] = 0x6000;", 2, store),
        ("cb->kq[cb->kq_head] = (u16)(((u16)cmd << 8) | data);",
         "cb->kq[cb->kq_head] = (0x60 << 8) | data;", 5, store),
        ("kq2[kq2_head] = (u16)(((u16)cmd << 8) | data);",
         "kq2[kq2_head] = (0x60 << 8) | data;", 6, store),
        ("kq2[kq2_head] = (u16)(((u16)cmd << 8) | data);",
         "kq2[idx[kq2_head]] |= 0x6000;", 6, store),
        ("kq_put(0xd3, aux);", "cb->kq[cb->kq_head] = (cmd << 8) | data;", 16, store),
        ("kq_put(0xd3, aux);", "kq2[kq2_head] = (cmd << 8) | data;", 16, store),
        ("e = cb->kq[cb->kq_tail];", "e = 0x6000;", 10, command),
        ("e = cb->kq[cb->kq_tail];", "e = cb->kq[cb->kq_tail];\n    e = 0x6000;",
         11, command),
        ("outb(0x64, (u8)(e >> 8));", "outb(0x64, 0xD2);", 9, "unchecked queue drain"),
        ("outb(0x64, (u8)(e >> 8));", "outb(0x64, (u8)e);", 10, command),
    ]
    for old, new, line, problem in mutations:
        cases.append((QUEUE, queue.replace(old, new), (line, problem)))
    cases.append((SHELL, shell.replace("[ cs : cb + CB_KQ + bx ]", "6000h"), (4, command)))

    for path, source, expected in cases:
        problems = list(scan({path: source}))
        if expected:
            line, fragment = expected
            if any(problem.startswith(f"{path}:{line}: ") and fragment in problem
                   for problem in problems):
                continue
        elif not problems:
            continue
        raise ValueError(f"self-test expected {expected!r} for {source!r}, got {problems}")
    return len(cases)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    try:
        cases = self_test()
        if args.self_test:
            print(f"OK: kbc check self-test: {cases} cases")
            return 0
        sources = read_sources(args.root)
        problems = list(scan(sources))
    except (OSError, ValueError) as exc:
        print(f"ERROR: kbc check: {exc}")
        return 1
    if problems:
        print("ERROR: kbc check:")
        for problem in problems:
            print("  " + problem)
        return 1
    print(f"OK: kbc check: {len(sources)} source files ({cases} self-test cases)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
