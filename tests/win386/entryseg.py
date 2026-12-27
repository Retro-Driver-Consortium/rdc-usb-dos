#!/usr/bin/env python3
"""entryseg.py - the VxD entry declares its external dispatch under the code segment.

NASM frames an external near call from the segment current at the extern's declaration. With
the declaration under _LDATA the call to _rdcu_vxd_control carried a relocation against the data
object, which Windows 3.0 and 3.1x did not resolve at Sys_Critical_Init (the black screen of the
enhanced-mode readings E1 and E3; readings F1 and F3 with the call resolved in the code object
reached Program Manager). This check reads src/win386/rdcuent.asm and holds both externs under
_LTEXT, and holds the call to the same _LTEXT segment.

Usage: python entryseg.py [path to rdcuent.asm]
"""
import re
import subprocess
import sys
from pathlib import Path

NAME = "_rdcu_vxd_control"
OTHER = "RDCU_BSS_END"


def check_poison(source, control):
    """The test-only E4 probe of record 0010, section 20.9: the macro expands to nothing
    outside the poison images, and its steps keep their places in Control: the count before
    the clear, the probe after it, the skip before the dispatch, the fill after it."""
    body = source.split("\n%macro poison 1\n", 1)[1].split("\n%endmacro", 1)[0].splitlines()
    assert body[0].strip() == "%ifdef RDCU_VXD_POISON" and body[-1].strip() == "%endif" and (
        sum(line.strip().startswith("%if") for line in body)
        == sum(line.strip() == "%endif" for line in body)), "poison steps outside the poison build"
    # The PUSHAD frame: EDI at [esp], ..., EBX at +16, EDX +20, ECX +24, EAX +28. The count
    # hands its result to the probe in EBX; the fill reads the message the caller saved in EAX.
    steps = {}
    for line in body:
        code = line.split(";")[0].strip()
        if code.startswith(("%ifidn", "%elifidn")):
            current = code.split()[-1]
            steps[current] = []
        elif code and not code.startswith("%"):
            steps.setdefault(current, []).append(code)
    frame = [code for step in steps.values() for code in step if "[esp" in code]
    assert frame == ["mov [esp+16], eax", "mov eax, [esp+28]"] and (
        "mov [esp+16], eax" in steps["count"] and "mov eax, [esp+28]" in steps["fill"]), (
        "poison steps misread the PUSHAD frame")
    lines = [line.split(";")[0].strip() for line in control.splitlines()]
    steps = [(number, line) for number, line in enumerate(lines) if line.startswith("poison ")]
    where = {line: number for number, line in steps}
    marks = {mark: lines.index(mark) for mark in (".clear:", "jb .clear", ".dispatch:", "call _rdcu_vxd_control")}
    assert [line for _, line in steps] == ["poison count", "poison probe", "poison skip", "poison fill"] and (
        where["poison count"] < marks[".clear:"] < marks["jb .clear"] < where["poison probe"]
        < marks[".dispatch:"] < where["poison skip"] < marks["call _rdcu_vxd_control"]
        < where["poison fill"]), "poison steps out of order"


def check(path):
    source = path.read_text(encoding="ascii")
    control = source.split("\nControl:", 1)[1].split("\n.dispatch:", 1)[0]
    # Only BSS bounds and writes are needed on the critical path before dispatch.
    preclear = control.split("\n.clear:", 1)[0]
    assert not any("[" in line.split(";")[0] for line in preclear.splitlines()), (
        "pre-clear read of uninitialized data")
    clear = [line.split(";")[0].strip() for line in control.split("\n.clear:", 1)[1].splitlines()]
    assert [line for line in clear if line and not line.startswith(("trace ", "poison "))] == [
        "mov dword [ecx], eax", "add ecx, 4", "cmp ecx, edi", "jb .clear"
    ], "BSS must be cleared before dispatch"
    check_poison(source, source.split("\nControl:", 1)[1].split("\nglobal _rdcu_vmm_version", 1)[0])

    segment, declared, other, called = None, None, None, []
    for number, line in enumerate(path.read_text().splitlines(), 1):
        code = line.split(";")[0].strip()
        if m := re.match(r"\[?\s*(?:segment|section)\s+(\w+)", code, re.I):
            segment = m[1]
        elif re.match(r"extern\s+%s\b" % NAME, code):
            declared = (segment, number)
        elif re.match(r"extern\s+%s\b" % OTHER, code):
            other = (segment, number)
        elif re.match(r"call\s+%s\b" % NAME, code):
            called.append((segment, number))
    assert declared, "%s is not declared" % NAME
    assert declared[0] == "_LTEXT", "%s is declared under %s (line %d), not _LTEXT" % (NAME, declared[0], declared[1])
    assert other and other[0] == "_LTEXT", "%s is not declared under _LTEXT" % OTHER
    assert called and all(seg == "_LTEXT" for seg, _ in called), "the call is outside _LTEXT"
    print("entryseg: %s declared under _LTEXT (line %d), called from _LTEXT" % (NAME, declared[1]))
    return source


def main():
    path = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / "src/win386/rdcuent.asm"
    source = check(path)
    if len(sys.argv) > 2:
        work = Path(sys.argv[2])
        work.mkdir(exist_ok=True)
        altered = work / path.name
        altered.write_text(source.replace("        trace 'B'",
                                          "        mov edx, [ecx]\n        trace 'B'", 1),
                           encoding="ascii")
        result = subprocess.run([sys.executable, "-I", "-B", __file__, str(altered)],
                                capture_output=True, text=True, timeout=30)
        assert result.returncode == 1 and (
            "AssertionError: pre-clear read of uninitialized data" in result.stderr
        ), result.stderr
        print("entryseg: altered entry rejected at the pre-clear data read (exit 1)")
        # The probe moved before the clear would report the pattern the clear then removes.
        for name, old, new, reason in (
                ("probe-before-clear", "        poison count\n", "        poison count\n        poison probe\n",
                 "poison steps out of order"),
                ("poison-unguarded", "%macro poison 1\n%ifdef RDCU_VXD_POISON\n", "%macro poison 1\n%ifdef RDCU_CONTRACT\n",
                 "poison steps outside the poison build"),
                ("fill-reads-ecx", "        mov eax, [esp+28]", "        mov eax, [esp+24]",
                 "poison steps misread the PUSHAD frame"),
                ("count-into-edx", "        mov [esp+16], eax", "        mov [esp+20], eax",
                 "poison steps misread the PUSHAD frame")):
            folder = work / name
            folder.mkdir(exist_ok=True)
            altered = folder / path.name
            assert source.count(old) == 1, name
            altered.write_text(source.replace(old, new, 1), encoding="ascii")
            result = subprocess.run([sys.executable, "-I", "-B", __file__, str(altered)],
                                    capture_output=True, text=True, timeout=30)
            assert result.returncode == 1 and "AssertionError: " + reason in result.stderr, result.stderr
            print(f"entryseg: altered entry {name} rejected: {reason} (exit 1)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
