"""Hold the built out folder to the enhanced-mode admission gate, then its altered copies.

Record 0010, section 20.9. The folder as built must pass scripts/rdcu-package.py's
release check. Each altered copy (a gate opened before its readings or lacking one, unlike
images paired, a lost verification marker, Setup or the settings file naming a closed
image, a diagnostic image among the normal ones, a missing image) must fail with its
named reason, and the gate opened with every reading ticked must pass.
"""

import argparse
import hashlib
from pathlib import Path
import re
import runpy
import shutil


ROOT = Path(__file__).resolve().parents[2]
IMPORTS = runpy.run_path(str(ROOT / "scripts/check-imports.py"))
PACKAGE = runpy.run_path(str(ROOT / "scripts/rdcu-package.py"))
FILES = ("win/SETUP.EXE", "dos/RDCUDOS.SYS", "dos/RDCUINS.EXE", "dos/RDCUUNI.EXE", "dos/RDCUSBD.INI",
         "win/RDCUENH.386", "win/RDCUW30.386", "dos/test/RDCUDOSF.SYS")


def stage(out, folder):
    if folder.exists():
        shutil.rmtree(folder)
    for name in FILES:
        target = folder / "out" / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(out / name, target)
    shutil.copyfile(PACKAGE["GATE_FILE"], folder / "enhgate.txt")
    shutil.copyfile(ROOT / "docs/roadmap.md", folder / "roadmap.md")
    (folder / "maps").mkdir()
    for name in FILES:
        if name.endswith(".386"):
            mapped = Path(name).stem.lower() + ".map"
            shutil.copyfile(MAPS / mapped, folder / "maps" / mapped)
    return folder


def edit_text(path, old, new, count=1):
    text = path.read_bytes().decode("ascii").replace("\r\n", "\n")
    if len(re.findall(old, text, re.M)) != count:
        raise SystemExit(f"{path.name}: expected {count} match of {old!r}")
    path.write_text(re.sub(old, new, text, flags=re.M), encoding="ascii", newline="")


def edit_bytes(path, change):
    data = bytearray(path.read_bytes())
    change(data)
    path.write_bytes(data)


def shell_identity(folder):
    shell = (folder / "out/dos/RDCUDOS.SYS").read_bytes()
    stamp = b"RDCU DOS identity\0"
    at = shell.find(stamp) + len(stamp)
    return shell[at:at + 4], shell[at + 4:at + 44], shell[at + 44:at + 76]


def flip(marker):
    def change(data):
        at = bytes(data).find(marker)
        if at < 0:
            raise SystemExit("marker not found to alter")
        data[at + len(marker) - 1] ^= 0x01
    return change


def plant_marker(data):
    code = next(item for item in PACKAGE["le_objects"](bytes(data)) if item["flags"] & 6 == 4)
    at = code["spans"][0][0] + 64
    # clear of the six bytes of a service call, which would change the image's calls instead
    while b"\xcd\x20" in data[at - 5:at + 9]:
        at += 1
    data[at:at + 8] = bytes.fromhex("B0 52 E6 E9 B0 44 E6 E9")


def gate_close(folder, image):
    # whatever the checked-in row says
    edit_text(folder / "enhgate.txt", r"^(" + re.escape(image) + r" +\w+ +)(closed|open)", r"\1closed")


def untick(folder, task):
    edit_text(folder / "roadmap.md", r"^- \[[ x]\] " + re.escape(task) + r"(?![\w.-])", "- [ ] " + task)


def forget(folder, image):
    """the image's name taken out of the programs, as a build with its row closed has them"""
    for name in ("out/dos/RDCUINS.EXE", "out/dos/RDCUUNI.EXE", "out/win/SETUP.EXE"):
        edit_bytes(folder / name, lambda data: data.__setitem__(
            slice(None), bytes(data).replace(image.encode("ascii"), b"X" + image[1:].encode("ascii"))))


def closed(image, change):
    def alter(folder):
        gate_close(folder, image)
        forget(folder, image)
        change(folder)
    return alter


def gate_open(folder):
    # whatever the checked-in row and roadmap say
    untick(folder, "7.2-R")
    edit_text(folder / "enhgate.txt", r"^(RDCUENH\.386 +030A +)(closed|open)", r"\1open")


def tick_readings(folder, own=False):
    extra = sum(PACKAGE["GATE_OWN_READINGS"].values(), ()) if own else ()
    for task in PACKAGE["GATE_READINGS"] + extra:
        edit_text(folder / "roadmap.md", r"^- \[[ x]\] " + re.escape(task) + r"(?![\w.-])", "- [x] " + task)


def append_setting(folder, lines):
    """lines in a section of their own at the settings file's end, ahead of no end mark"""
    path = folder / "out/dos/RDCUSBD.INI"
    path.write_bytes(path.read_bytes().split(b"\x1a")[0] + b"\r\n[RdcUsb]\r\n" + lines)


def alterations():
    def unlike(folder):
        contract, pins, package = shell_identity(folder)
        edit_bytes(folder / "out/win/RDCUENH.386", flip(package))

    def pins_lost(folder):
        contract, pins, package = shell_identity(folder)
        edit_bytes(folder / "out/win/RDCUW30.386", flip(pins + contract))

    def dos_lost(folder):
        edit_bytes(folder / "out/dos/RDCUDOS.SYS", flip(b"RDCU DOS identity\0"))

    def setup_names(folder):
        edit_bytes(folder / "out/dos/RDCUINS.EXE", lambda data: data.extend(b"RDCUENH.386\0"))

    def ini_selects(folder):
        append_setting(folder, b"RdcUsbDosWinVxd=30\r\n")

    def missing(folder):
        (folder / "out/win/RDCUW30.386").unlink()

    def swapped(folder):
        win = folder / "out/win"
        enh, w30 = (win / "RDCUENH.386").read_bytes(), (win / "RDCUW30.386").read_bytes()
        (win / "RDCUENH.386").write_bytes(w30)
        (win / "RDCUW30.386").write_bytes(enh)

    def planted(call, before=None):
        def change(folder):
            image = folder / "out/win/RDCUW30.386"
            built = image.read_bytes()
            IMPORTS["plant_le_call"](str(image), str(image), call)
            if before is not None:
                # the byte in front chosen, so that no documented bytes arise by chance
                edit_bytes(image, lambda data: data.__setitem__(
                    next(i for i, (a, b) in enumerate(zip(built, data)) if a != b) - 1, before))
        return change

    def twice_match(folder):
        # A documented match passes once, its bytes exactly twice do not. A match the
        # image holds has passed with the image as built; else one is planted and passes.
        image = folder / "out/win/RDCUW30.386"
        lists = str(ROOT / "scripts/imports")
        rows = IMPORTS["parse_list"](str(ROOT / "scripts/imports/rdcuw30.386-x86.allow"), "all")[1]
        hit = {IMPORTS["key"](found[0]) for found in IMPORTS["le_hits"](image.read_bytes())[0]}
        match = next((proof for name, proof in rows.items() if name in hit), None)
        if match is None:
            (_, service), match = next(iter(rows.items()))

            def change(data):
                # copies the file holds outside the objects go first, then a call is
                # planted to find a free place, and the match over it
                while (stray := data.find(match)) >= 0:
                    data[stray:stray + len(match)] = bytes(len(match))
                image.write_bytes(data)
                before = bytes(data)
                IMPORTS["plant_le_call"](str(image), str(image), "VXD!" + service)
                data[:] = image.read_bytes()
                at = next(i for i, (a, b) in enumerate(zip(before, data)) if a != b)
                at -= match.find(b"\xCD\x20")
                data[at:at + len(match)] = match
            edit_bytes(image, change)
            difference = IMPORTS["service_difference"](str(image), lists, str(folder / "maps"))
            if difference:
                raise SystemExit(f"relgate: a documented match once in the image is refused: {difference}")
        # counted here too, not only by the check under test
        if image.read_bytes().count(match) != 1:
            raise SystemExit("relgate: the documented match is not in the image once")
        edit_bytes(image, lambda data: data.extend(match))
        if image.read_bytes().count(match) != 2:
            raise SystemExit("relgate: the documented match is not in the altered image twice")

    def missing_map(folder):
        (folder / "maps/rdcuw30.map").unlink()

    def other_map(folder):
        edit_text(folder / "maps/rdcuw30.map", r"^Image SHA-256: [0-9a-f]{64}$",
                  "Image SHA-256: " + "0" * 64)

    def bare_map(folder):
        path = folder / "maps/rdcuw30.map"
        digest = [line for line in path.read_text(encoding="ascii").splitlines()
                  if line.startswith(IMPORTS["MAP_IMAGE_LINE"])]
        path.write_text(digest[0] + "\n", encoding="ascii")

    def diagnostic_shell(folder):
        shutil.copyfile(folder / "out/dos/test/RDCUDOSF.SYS", folder / "out/dos/RDCUDOS.SYS")

    def trace_shell(folder):
        edit_bytes(folder / "out/dos/RDCUDOS.SYS", lambda data: data.extend(b"RDCUWIN: 1605h entry\0"))

    def selects(value):
        def change(folder):
            append_setting(folder, b"rdcusbdoswinvxd = " + value + b" ; selected\r\n")
        return change

    def duplicate_tick(folder):
        gate_open(folder)
        path = folder / "roadmap.md"
        path.write_bytes(path.read_bytes() + b"\r\n- [x] 7.2-R A later copy of the reading\r\n")

    def w30_open(folder):
        # the common readings ticked, the image's own still owed
        tick_readings(folder)
        untick(folder, "7.13-R")
        edit_text(folder / "enhgate.txt", r"^(RDCUW30\.386 +0300 +)(closed|open)", r"\1open")

    return (
        ("open-early", gate_open, "RDCUENH.386: admission opened before reading 7.2-R"),
        # each row on its own: the check stops at the first it refuses
        *(("drop-reading-" + image[:-4], lambda folder, image=image: edit_text(
            folder / "enhgate.txt", r"^(" + re.escape(image) + r" .*?) 7\.9-R(?= |$)", r"\1"),
           "gate lacks reading 7.9-R") for image in ("RDCUENH.386", "RDCUW30.386")),
        *(("unknown-reading-" + image[:-4], lambda folder, image=image: edit_text(
            folder / "enhgate.txt", r"^(" + re.escape(image) + r" .*? 7\.9-R)(?= |$)", r"\1 7.99-R"),
           "gate names no roadmap reading task 7.99-R") for image in ("RDCUENH.386", "RDCUW30.386")),
        ("unlike-pair", unlike, "RDCUENH.386: lost package marker, or unlike the DOS shell"),
        ("lost-pin-marker", pins_lost, "RDCUW30.386: lost pin and contract marker, or unlike the DOS shell"),
        ("lost-dos-marker", dos_lost, "RDCUDOS.SYS: lost DOS identity marker"),
        ("setup-installs", closed("RDCUENH.386", setup_names), "RDCUINS.EXE: installs RDCUENH.386, whose admission is closed"),
        ("settings-select", closed("RDCUW30.386", ini_selects), "RDCUSBD.INI: selects RDCUW30.386, whose admission is closed"),
        ("diagnostic-image", lambda folder: edit_bytes(folder / "out/win/RDCUENH.386", plant_marker),
         "RDCUENH.386: diagnostic hook in a normal image"),
        ("missing-image", missing, "RDCUW30.386"),
        ("swapped-images", swapped, "RDCUENH.386: service calls differ from its list"),
        ("planted-call", planted("VXD!0005.0007"), "RDCUW30.386: service calls differ from its list"),
        # the key of a documented byte match, where its instructions are not
        ("planted-scan-key", planted("VXD!D189.0000", before=0x90), "RDCUW30.386: service calls differ from its list"),
        ("twice-scan-match", twice_match, "RDCUW30.386: service calls differ from its list"),
        ("other-map", other_map, "RDCUW30.386: its link map does not describe it"),
        ("missing-map", missing_map, "RDCUW30.386: its link map is missing"),
        ("bare-map", bare_map, "RDCUW30.386: its link map names no symbol"),
        # with a hit the list does not have, as a CD 20 in a near call's displacement is without
        # the map's symbols: the map is named first, in every build
        ("missing-map-with-hit", lambda folder: (planted("VXD!0005.0007")(folder), missing_map(folder)),
         "RDCUW30.386: its link map is missing"),
        ("bare-map-with-hit", lambda folder: (bare_map(folder), planted("VXD!0005.0007")(folder)),
         "RDCUW30.386: its link map names no symbol"),
        ("diagnostic-shell", diagnostic_shell, "RDCUDOS.SYS: a diagnostic shell, or its offer differs"),
        ("trace-shell", trace_shell, "RDCUDOS.SYS: a diagnostic shell, with the hand-over trace"),
        ("settings-leading-zero", closed("RDCUENH.386", selects(b"031")), "RDCUSBD.INI: selects RDCUENH.386"),
        ("settings-hexadecimal", closed("RDCUENH.386", selects(b"0x1F")), "RDCUSBD.INI: selects RDCUENH.386"),
        ("settings-hash-comment", closed("RDCUENH.386", selects(b"31 # selected")), "RDCUSBD.INI: selects RDCUENH.386"),
        ("settings-later-line", closed("RDCUW30.386", selects(b"0\r\nRdcUsbDosWinVxd=30")), "RDCUSBD.INI: selects RDCUW30.386"),
        ("settings-past-limit", closed("RDCUENH.386", selects(b"31\r\n" + b"; filler line\r\n" * 4700 + b"RdcUsbDosWinVxd=0")),
         "RDCUSBD.INI: selects RDCUENH.386"),
        ("duplicate-tick", duplicate_tick, "roadmap names reading task 7.2-R twice"),
        ("open-held-image", w30_open, "RDCUW30.386: admission opened before reading 7.13-R"),
    )


MAPS = None     # --maps: the folder of the enhanced mode images' link maps


def scan_cases(work):
    """The rule for CD 20 hits (scripts/check-imports.py, le_services), on images made
    here: what stands around a hit decides nothing, only a SCAN row does."""
    services, fixture = IMPORTS["le_services"], IMPORTS["le_fixture"]
    work.mkdir(parents=True, exist_ok=True)

    def expect(what, image, rows, calls):
        got = services(image, rows)[0]
        if got != calls:
            raise SystemExit(f"relgate: {what}: expected {calls}, got {got}")

    # calls that code jumps to, which a reading of the instructions could take for data
    for what, code in (("a symbol inside an instruction", "EB 01 90 B0 E8 CD 20 00 00 03 00 C3"),
                       ("a 16-bit jump onto the call", "66 E9 02 00 90 E8 CD 20 00 00 03 00 C3")):
        expect(what, fixture(bytes.fromhex(code)), {}, ["VXD!0003.0000"])
    # a near call whose next instruction holds an E9 byte: a call until a row says what it is
    match = bytes.fromhex("E8 CD 20 00 00 B8 E9 F6 FF FF FF C0 C3")
    row = {("VXD", "E9B8.0000"): match}
    expect("an undocumented hit", fixture(match), {}, ["VXD!E9B8.0000"])
    expect("a documented hit", fixture(match), row, [])
    expect("a changed proof byte", fixture(match[:-2] + b"\xC1\xC3"), row, ["VXD!E9B8.0000"])
    expect("a second occurrence in another object", fixture(match, match), row, ["VXD!E9B8.0000"] * 2)
    expect("another hit of the key in another object", fixture(match, match[1:7]), row,
           ["VXD!E9B8.0000"] * 2)
    expect("the proof bytes a second time outside the objects", fixture(match) + match, row,
           ["VXD!E9B8.0000"])
    # the refusal shows the bytes, the symbol and the offset
    image = work / "HIT.386"
    image.write_bytes(fixture(b"\x90" * 16 + match))
    (work / "hit.map").write_text("0001:00000010  near_call_\n" + IMPORTS["MAP_IMAGE_LINE"]
                                  + hashlib.sha256(image.read_bytes()).hexdigest() + "\n", encoding="ascii")
    (work / "hit.386-x86.allow").write_text("VXD!0001.0000 all VMM Get_VMM_Version\n", encoding="ascii")
    shown = IMPORTS["service_difference"](image, str(work), str(work))
    for part in ("VXD!0001.0000 is in the list and not in the image",
                 "near_call_+0x1", "offset 0x11", "E8 [CD 20 00 00 B8 E9] F6"):
        if part not in shown:
            raise SystemExit(f"relgate: the refusal lacks {part!r}: {shown}")
    # a SCAN row is held to its form: its bytes are of its own service
    path = work / "bad.386-x86.allow"
    for line in ("VXD!E9B8.0001 all SCAN unit E8CD200000B8E9 another service",
                 "VXD!E9B8.0000 all SCAN unit CD200000B8E9 no more than a call",
                 "VXD!E9B8.0000 all SCAN unit: no proof bytes here"):
        path.write_text(line + "\n", encoding="ascii")
        try:
            IMPORTS["parse_list"](str(path), "all")
        except IMPORTS["Refused"]:
            continue
        raise SystemExit(f"relgate: a bad SCAN row is taken: {line}")
    try:
        PACKAGE["check_release"](work, None)
    except ValueError as error:
        if "link maps" not in str(error):
            raise
    else:
        raise SystemExit("relgate: the release check runs with no link maps")
    shutil.rmtree(work)


def check(folder):
    PACKAGE["check_release"](folder / "out", roadmap=folder / "roadmap.md", gate=folder / "enhgate.txt",
                             maps=folder / "maps")


def unselected():
    """Settings files that name a closed image without selecting it, as the DOS driver reads them."""
    line = b"RdcUsbDosWinVxd=31"
    return (("other-section", b"\r\n[Other]\r\n" + line), ("later-zero", line + b"\r\nRdcUsbDosWinVxd=0"),
            ("commented", b"  # " + line), ("not-a-number", line + b"#1"),
            ("after-end", b"\x1a\r\n" + line))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True, help="the built out folder")
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--maps", type=Path, required=True,
                        help="the folder of the enhanced mode images' link maps")
    args = parser.parse_args()
    global MAPS
    MAPS = args.maps.resolve()
    work = args.work.resolve()
    scan_cases(work / "scan-rows")
    check(stage(args.out, work / "as-built"))
    cases = alterations()
    for name, alter, reason in cases:
        folder = stage(args.out, work / name)
        alter(folder)
        try:
            check(folder)
        except (ValueError, OSError) as error:
            if reason not in str(error):
                raise SystemExit(f"{name}: expected {reason!r}, got {error}") from error
            print(f"relgate: {name} rejected: {error}", flush=True)
        else:
            raise SystemExit(f"relgate: altered copy {name} was accepted")
        shutil.rmtree(folder)
    for name, lines in unselected():
        # the named image's row closed, so that a selection read where there is none is refused,
        # and the settings file this case's own
        folder = stage(args.out, work / name)
        gate_close(folder, "RDCUENH.386")
        forget(folder, "RDCUENH.386")
        (folder / "out/dos/RDCUSBD.INI").write_bytes(b"[RdcUsb]\r\n" + lines + b"\r\n")
        check(folder)
        shutil.rmtree(folder)
    # The positive control: every reading ticked, and the gate may open.
    folder = stage(args.out, work / "open-with-readings")
    gate_open(folder)
    tick_readings(folder)
    check(folder)
    shutil.rmtree(folder)
    shutil.rmtree(work / "as-built")
    print(f"relgate: {len(cases)} altered copies rejected; the gate opens with its readings ticked")


if __name__ == "__main__":
    main()
