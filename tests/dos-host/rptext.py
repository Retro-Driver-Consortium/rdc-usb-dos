#!/usr/bin/env python3
"""rptext.py - the host test of RDCUDOS.SYS's request for INIT's proof lines and their print
(src/dos/rdcuinit.inc, rp_io and rp_text; design record 0002, section 4.50).

Test code, not a driver of this project; written new in rdc-usb-dos. The lines of
src/dos/rdcuinit.inc from rp_io to the end of its layout check, and from rp_text to the
section after it, are written to a work folder and assembled by NASM with a stub of the shell's
facts and its parameters; the bytes run on tests/boot/rm386.py's interpreter of the 386's
real mode. callcore and rp_chr are near procedures the interpreter answers: callcore as
the image's init entry does with the report's mark (it checks the block it was given and
writes the text the case gives), rp_chr by recording each character with the quiet byte as
it was. Each case checks the facts copied into the block, the mark and the block's address
during the call and as they were after it, what was printed and with which quiet state, and
the carry. Each altered copy must fail.

    python rptext.py --nasm EXE --work DIR

Python 3, standard library only; exit code 1 on any failure.
"""

import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DOS = os.path.normpath(os.path.join(HERE, "..", "..", "src", "dos"))
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "boot")))
sys.path.insert(0, os.path.dirname(HERE))
import altpar  # noqa: E402
import rm386  # noqa: E402

AX, CX, DX, BX, SP, BP, SI, DI = range(8)
ES, CS, SS, DS, FS, GS = range(6)
BASE = 0x1000
SSEG = 0x3000
REPORT = 0x50524452
PARAMS = 0x32504452
INILIN = 0x00012340

NAMES = ["rp_text", "rp_io", "sum_buf", "test_res", "params", "p_ini_lin", "p_params_magic", "quiet",
         "emb_kb", "emb_phys", "pd_phys", "imgtotal", "a20_local", "vcpi_ok", "rm_seg", "res_end",
         "drv_lin", "callcore", "rp_chr", "stop"]

STUB = """; written by tests/dos-host/rptext.py; not tracked
        bits 16
        cpu 386
        org 0
SUM_MAX         equ 64
RDCU_REPORT_MAGIC equ 50524452h
RDCU_PARAMS_MAGIC equ 32504452h
        dw """ + ", ".join(NAMES) + """
quiet           db 1
a20_local       db 0
vcpi_ok         db 0
                align 4
drv_lin         dd 0
emb_kb          dw 0
emb_phys        dd 0
pd_phys         dd 0
imgtotal        dd 0
rm_seg          dw 0
res_end         dw 0
params          times 16 db 0
p_ini_lin       dd 0
p_params_magic  dd RDCU_PARAMS_MAGIC
test_res        times 48 db 0
sum_buf         times SUM_MAX db 0EEh
callcore:       ret
rp_chr:         ret
stop:           hlt
"""


def sources():
    with open(os.path.join(DOS, "rdcuinit.inc"), encoding="ascii", newline="") as f:
        lines = f.read().replace("\r\n", "\n").split("\n")
    a = next(i for i, l in enumerate(lines) if l.startswith("rp_io:"))
    b = next(i for i, l in enumerate(lines) if i > a and l.startswith("%endif"))
    c = next(i for i, l in enumerate(lines) if l.startswith("rp_text:"))
    d = next(i for i, l in enumerate(lines) if i > c and l.startswith("; -----"))
    return "\n".join(lines[a:b + 1]) + "\n" + "\n".join(lines[c:d])


def build(text, nasm, work, name):
    asm = os.path.join(work, name + ".asm")
    out = os.path.join(work, name + ".bin")
    with open(asm, "w", encoding="ascii", newline="\r\n") as f:
        f.write("\n".join([STUB, text, ""]))
    altpar.run([nasm, "-f", "bin", "-o", out, asm], cwd=work, check=True)
    with open(out, "rb") as f:
        return f.read()


def alter(text, old, new):
    assert text.count(old) == 1, (old, text.count(old))
    return text.replace(old, new)


def altered(text):
    return [
        ("the block's address not given", alter(text, "        mov [p_ini_lin], eax\n", "")),
        ("the block's address left after the call", alter(text, "        pop dword [p_ini_lin]\n", "        pop eax\n")),
        ("the mark not set", alter(text, "        mov dword [p_params_magic], RDCU_REPORT_MAGIC\n", "")),
        ("the mark not put back", alter(text, "        mov dword [p_params_magic], RDCU_PARAMS_MAGIC\n", "")),
        ("another entry asked", alter(text, "        xor eax, eax                    ; RDCU_E_INIT", "        mov eax, 1                      ; RDCU_E_INIT")),
        ("the parameters' address not given", alter(text, "        add ebx, params\n", "")),
        ("the text's address not the summary's", alter(text, "        add eax, sum_buf - test_res\n", "")),
        ("the test's address not given", alter(text, "        mov [rp_test_lin], eax\n", "")),
        ("the text not emptied first", alter(text, "        mov byte [sum_buf], 0\n", "")),
        ("the block's size not kept", alter(text, "rp_text_size    dd SUM_MAX", "rp_text_size    dd 0")),
        ("the block's kilobytes not copied", alter(text, "        mov [rp_emb_kb], ax\n", "")),
        ("the physical address not copied", alter(text, "        mov [rp_emb_phys], eax\n", "")),
        ("the page directory not copied", alter(text, "        mov [rp_pd_phys], eax\n", "")),
        ("the image's bytes not copied", alter(text, "        mov [rp_img], eax\n", "")),
        ("A20 and VCPI not copied", alter(text, "        mov [rp_a20], ax\n", "")),
        ("the segment not copied", alter(text, "        mov [rp_seg], ax\n", "")),
        ("the resident bytes not copied", alter(text, "        mov [rp_res], ax\n", "")),
        ("the error mark printed", alter(text, "        cmp bl, 1\n        jne .c\n", "")),
        ("the error mark leaves the quiet mode", alter(text, "        mov byte [quiet], 0\n        jmp .p\n", "        jmp .p\n")),
        ("the answer 1 taken as passed", alter(text, ".e:     cmp eax, 1", ".e:     cmp eax, 2")),
        ("the answer's carry the other way", alter(text, "        cmc\n        ret\n", "        ret\n")),
        ("the last character not printed", alter(text, "        inc si\n        test bl, bl\n", "        inc si\n        cmp byte [si], 0\n        je .e\n        test bl, bl\n")),
    ]


class First(Exception):
    pass


class Suite:
    def __init__(self, binary, first=False):
        self.binary = binary
        self.first = first
        self.off = {n: binary[2 * i] | binary[2 * i + 1] << 8 for i, n in enumerate(NAMES)}
        self.checks = 0
        self.fails = []

    def chk(self, ok, what):
        self.checks += 1
        if not ok:
            self.fails.append(what)
            if self.first:
                raise First()

    def case(self, what, text, answer, cf, quiet=1, write=True):
        c = rm386.CPU()
        c.limit = 200000
        b = BASE * 16
        o = self.off
        c.mem[b:b + len(self.binary)] = self.binary
        drv = b

        def w16(n, v):
            c.mem[b + o[n]:b + o[n] + 2] = struct.pack("<H", v)

        def w32(n, v):
            c.mem[b + o[n]:b + o[n] + 4] = struct.pack("<I", v)

        def r32(off):
            return struct.unpack_from("<I", c.mem, b + off)[0]
        w32("drv_lin", drv)
        w16("emb_kb", 4096)
        w32("emb_phys", 0x00400000)
        w32("pd_phys", 0x0040F000)
        w32("imgtotal", 261120)
        c.mem[b + o["a20_local"]] = 2
        c.mem[b + o["vcpi_ok"]] = 1
        w16("rm_seg", 0x0A2B)
        w16("res_end", 27776)
        w32("p_ini_lin", INILIN)
        c.mem[b + o["quiet"]] = quiet
        seen = {}
        out = []

        def core(c):
            io = b + o["rp_io"]
            seen["eax"] = c.get(AX, 32)
            seen["ebx"] = c.get(BX, 32)
            seen["magic"] = r32(o["p_params_magic"])
            seen["ini"] = r32(o["p_ini_lin"])
            seen["io"] = bytes(c.mem[io:io + 52])
            seen["first"] = c.mem[b + o["sum_buf"]]
            if write:
                t = text.encode("ascii") + b"\0"
                lin = struct.unpack_from("<I", c.mem, io + 44)[0]
                size = struct.unpack_from("<I", c.mem, io + 48)[0]
                if lin == drv + o["sum_buf"] and len(t) <= size:
                    c.mem[lin:lin + len(t)] = t
            c.put(AX, 32, answer)

        def chr_(c):
            out.append((chr(c.get(AX, 8)), c.mem[b + o["quiet"]]))
        c.calls[(BASE, o["callcore"])] = core
        c.calls[(BASE, o["rp_chr"])] = chr_
        c.s = [0x5555, BASE, SSEG, BASE, 0, 0]
        c.put(SP, 16, 0x0800)
        c.push(o["stop"], 16)
        c.ip = o["rp_text"]
        c.stops = {(BASE, o["stop"]): "returned"}
        err = None
        try:
            c.run()
        except rm386.Stop as e:
            if e.why != "returned":
                err = "stopped: %s" % e.why
        except (rm386.Unsupported, rm386.Halt, IndexError, ValueError, KeyError) as e:
            err = "stopped: %r" % e
        self.chk(err is None, "%s: %s" % (what, err))
        if err is not None:
            return
        self.chk(c.get(SP, 16) == 0x0800, "%s: the stack" % what)
        self.chk(seen.get("eax") == 0 and seen.get("ebx") == drv + o["params"],
                 "%s: the entry and its parameters %r" % (what, seen))
        self.chk(seen.get("magic") == REPORT and seen.get("ini") == drv + o["rp_io"],
                 "%s: the mark and the block during the call" % what)
        self.chk(r32(o["p_params_magic"]) == PARAMS and r32(o["p_ini_lin"]) == INILIN,
                 "%s: the mark and the block after it" % what)
        self.chk(seen.get("first") == 0, "%s: the text emptied before the call" % what)
        io = seen.get("io", bytes(52))
        f = struct.unpack("<III HH IIII BBH I HH II", io)
        self.chk(f[2] == drv + o["test_res"] and f[5] == 4096 and f[6] == 0x00400000 and f[7] == 0x0040F000 and
                 f[8] == 261120 and f[9] == 2 and f[10] == 1 and f[13] == 0x0A2B and f[14] == 27776 and
                 f[15] == drv + o["sum_buf"] and f[16] == 64, "%s: the facts in the block %r" % (what, f))
        printed = "".join(ch for ch, _ in out)
        want = text.replace("\1", "") if write else ""
        self.chk(printed == want, "%s: printed %r" % (what, printed))
        # a character after an error mark is printed with the quiet mode off; before it, as it was
        q, ok = quiet, True
        k = 0
        for ch in text if write else "":
            if ch == "\1":
                q = 0
                continue
            if k >= len(out) or out[k] != (ch, q):
                ok = False
                break
            k += 1
        self.chk(ok, "%s: the quiet state of each character %r" % (what, out[:12]))
        self.chk(c.cf == cf, "%s: CF %d" % (what, c.cf))

    def run(self):
        try:
            self.case("passed", "A\r\nB\r\n", 0, 0)
            self.case("passed, the screen on", "A\r\n", 0, 0, quiet=0)
            self.case("an error line", "A\r\n\1E\r\nF\r\n", 1, 1)
            self.case("the init entry failed: the error last", "X\r\n\1I\r\n", 1, 1)
            self.case("refused by callcore: nothing printed, INIT fails", "", 0xFFFFFFFF, 1, write=False)
            self.case("no text, passed", "", 0, 0, write=False)
        except First:
            return
        except (IndexError, KeyError, AssertionError, struct.error) as e:
            self.fails.append("stopped: %r" % e)


def main():
    ap = argparse.ArgumentParser()
    altpar.add_arguments(ap)
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--work", required=True)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    if os.path.isfile(a.nasm):
        a.nasm = os.path.abspath(a.nasm)
    jobs = altpar.jobs_from(a)
    os.makedirs(a.work, exist_ok=True)
    text = sources()
    s = Suite(build(text, a.nasm, a.work, "rptext"))
    s.run()
    for f in s.fails[:30]:
        print("FAIL " + f)
    print("rptext: %d checks, %d failures" % (s.checks, len(s.fails)))
    bad = len(s.fails)
    alts = altered(text)

    def one(item):
        i, (what, t) = item
        work = os.path.join(a.work, "copy-%03d" % i)
        os.makedirs(work, exist_ok=True)
        x = Suite(build(t, a.nasm, work, "altered"), True)
        x.run()
        if not x.fails:
            print("FAIL an altered copy passed: " + what)
            return 1
        return 0

    rcs = altpar.run_ordered(one, enumerate(alts, 1), jobs, suite="rptext", name=lambda item: item[1][0])
    if rcs is None:
        return 130
    bad += sum(rcs)
    print("rptext: %d altered copies, each refused" % len(alts) if not bad else "rptext: failures")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
