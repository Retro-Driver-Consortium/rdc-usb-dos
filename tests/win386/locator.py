"""Hold the shell locator header to the assembled DOS shell, with altered copies of both.

The enhanced mode VxD finds the startup declaration the DOS shell returns at 1605h by
resident offsets that scripts/rdcu-package.py writes from the assembled shell (design
record 0010, section 21.6). Each altered header or shell here must be refused.
"""

import argparse
import os
from pathlib import Path
import runpy
import shutil
import struct
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]
PACKAGE = runpy.run_path(str(ROOT / "scripts/rdcu-package.py"))
CONTRACT = 0x2D


def assemble(nasm, source_dir, package, out, contract, settings_count):
    # The same interface setting as the generator's, which both builds take from the environment.
    api = os.environ.get("RDCU_API_V09") or "1"
    subprocess.run([str(nasm), "-f", "bin", f"-I{source_dir}/", f"-I{ROOT / 'src/include'}/",
                    f"-I{package}/", f"-DRDCU_CONTRACT=0x{contract:08X}", f"-DRDCU_API_V09={api}",
                    f"-DRDHO_CORE_SETTING_COUNT={settings_count}",
                    "-o", str(out), str(source_dir / "rdcudos.asm")],
                   check=True, timeout=120)
    return out.read_bytes()


def rejected(action, expected):
    try:
        action()
    except ValueError as error:
        if expected not in str(error):
            raise AssertionError(f"wrong refusal: {error}") from error
        print(f"Rejected: {error}")
    else:
        raise AssertionError(f"Expected refusal: {expected}")


def patched(shell, where, data):
    return shell[:where] + data + shell[where + len(data):]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nasm", required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--settings-count", type=int, required=True)
    parser.add_argument("--contract", type=lambda value: int(value, 0), default=CONTRACT)
    args = parser.parse_args()
    nasm = Path(args.nasm).resolve() if Path(args.nasm).is_file() else args.nasm
    work = args.work.resolve()
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)

    package = work / "package"
    PACKAGE["prepare_package"](package)
    shell = assemble(nasm, ROOT / "src/dos", package, work / "RDCUDOS.SYS", args.contract, args.settings_count)
    PACKAGE["prepare_locator"](package, nasm, args.contract, args.settings_count)
    values = PACKAGE["read_locator"](package)
    layout = PACKAGE["read_layout"](args.settings_count)
    def stamped(image):
        return PACKAGE["stamped_offer"](image, layout)

    def check(image, constants, expected_layout=layout):
        PACKAGE["check_locator"](image, constants, expected_layout, stamped(image))

    check(shell, values)
    print(f"Locator matches the shell: offer {values['OFFER']:#06x}, SIS {values['SIS']:#06x}")

    # The header is the same from a second assembly and carries no other constants.
    header = PACKAGE["locator_header"](values)
    assert header == (package / PACKAGE["LOCATOR_FILE"]).read_bytes()
    assert header.count(b"#define") == len(PACKAGE["LOCATOR_SYMBOLS"])

    # An altered header: each offset moved from the shell's. Each refusal is the one named.
    moved_refusals = {}
    for name in values:
        for delta in (1, -1, 0x10):
            moved = dict(values, **{name: values[name] + delta})
            try:
                check(shell, moved)
            except ValueError as error:
                moved_refusals[(name, delta)] = str(error)
            else:
                raise AssertionError(f"Accepted {name} moved by {delta}")
    # Each moved constant is refused for the reason recorded here.
    pinned = {
        ("ACTIVE", -1): "shell shared words differ from the locator",
        ("ACTIVE", 1): "locator spans of ACTIVE and ROUTE overlap",
        ("ACTIVE", 16): "locator spans of SIS and ACTIVE overlap",
        ("PATH", -1): "locator spans of SIS and PATH overlap",
        ("PATH", 1): "locator spans of PATH and OFFER overlap",
        ("PATH", 16): "locator spans of PATH and OFFER overlap",
        ("ROUTE", -1): "locator spans of ACTIVE and ROUTE overlap",
        ("ROUTE", 1): "locator spans of ROUTE and SIS overlap",
        ("ROUTE", 16): "locator spans of SIS and ROUTE overlap",
        ("SIS", -1): "locator spans of ROUTE and SIS overlap",
        ("SIS", 1): "locator spans of SIS and PATH overlap",
        ("SIS", 16): "locator spans of SIS and PATH overlap",
        ("CB", -1): "shell control block differs from the locator",
        ("CB", 1): "shell control block differs from the locator",
        ("CB", 16): "shell control block differs from the locator",
        ("OFFER", -1): "shell offer differs from the locator",
        ("OFFER", 1): "shell offer differs from the locator",
        ("OFFER", 16): "shell offer differs from the locator",
        ("RESIDENT_WORD", -1): "shell resident word differs from the locator",
        ("RESIDENT_WORD", 1): "shell resident word differs from the locator",
        ("RESIDENT_WORD", 16): "shell resident word differs from the locator",
    }
    # The offer is aligned after the path: with a gap there the SIS refuses a move into it.
    if values["OFFER"] > values["PATH"] + 96:
        pinned[("PATH", 1)] = "shell SIS differs from the locator"
    assert moved_refusals == pinned, moved_refusals

    # An altered shell: each declaration byte different from the locator's.
    sis, offer = values["SIS"], values["OFFER"]
    cases = (
        ("SIS version", patched(shell, sis, b"\x04"), "SIS differs"),
        ("SIS reference", patched(shell, sis + 10, struct.pack("<H", offer + 16)), "SIS differs"),
        ("SIS path", patched(shell, sis + 6, struct.pack("<H", values["PATH"] + 1)), "SIS differs"),
        ("SIS list", patched(shell, sis + 14, struct.pack("<H", offer)), "SIS differs"),
        ("offer signature", patched(shell, offer, b"RDHP"), "offer differs"),
        ("path not clear", patched(shell, values["PATH"] + 95, b"\x01"), "PATH storage"),
        ("active word", patched(shell, values["ACTIVE"], b"\x01"), "ACTIVE storage"),
        ("route word", patched(shell, values["ROUTE"], b"\x01"), "ROUTE storage"),
        ("short shell", shell[:offer + 2], "offer differs"),
        ("truncated inside the offer", shell[:offer + layout["RDHO_SIZE"] - 20], "outside the resident shell"),
    )
    for name, altered, expected in cases:
        print(f"Altered shell: {name}")
        rejected(lambda: check(altered, values), expected)

    # The marker stays where the locator says. The whole stamp, with its contract and package
    # bytes, is somewhere else past every span, and nothing else differs.
    stamp_at = stamped(shell)
    planted = bytearray(shell)
    stamp = bytes(planted[stamp_at:stamp_at + 52])
    planted[stamp_at + 4:stamp_at + 8] = b"\0" * 4
    planted += stamp
    assert stamped(bytes(planted)) == len(shell) and stamp_at == values["OFFER"]
    print("Altered shell: marker apart from the stamped offer")
    rejected(lambda: check(bytes(planted), values), "offer differs")
    assert PACKAGE["check_locator"](bytes(planted), values, layout, values["OFFER"]) is None

    # A shell built from altered sources moves its symbols: its own locator matches it and the
    # header written from the original refuses it.
    with tempfile.TemporaryDirectory(dir=work) as folder:
        source = Path(folder) / "dos"
        shutil.copytree(ROOT / "src/dos", source)
        win = source / "rdcuwin.inc"
        text = win.read_bytes()
        mark = b"ho_switches     db 0"
        assert text.count(mark) == 1
        win.write_bytes(text.replace(mark, b"ho_pad          dd 0\r\n" + mark))
        moved_shell = assemble(nasm, source, package, Path(folder) / "RDCUDOS.SYS", args.contract, args.settings_count)
        moved_values = PACKAGE["locator_values"](nasm, args.contract, args.settings_count, package, source)
        assert moved_values["SIS"] == values["SIS"] + 4 and moved_values != values
        check(moved_shell, moved_values)
        rejected(lambda: check(moved_shell, values), "differs from the locator")
        rejected(lambda: check(shell, moved_values), "differs from the locator")
        alignment = b"align 4, db 0\r\nho_active "
        assert text.count(alignment) == 1
        win.write_bytes(text.replace(alignment, b"align 4, db 0\r\n        db 0\r\nho_active "))
        unaligned_shell = assemble(nasm, source, package, Path(folder) / "RDCUDOS.SYS", args.contract, args.settings_count)
        unaligned_values = PACKAGE["locator_values"](nasm, args.contract, args.settings_count, package, source)
        print("Altered source: misaligned generation words")
        rejected(lambda: check(unaligned_shell, unaligned_values), "locator ACTIVE is not four-byte aligned")
    print("Shell locator checks passed")


if __name__ == "__main__":
    main()
