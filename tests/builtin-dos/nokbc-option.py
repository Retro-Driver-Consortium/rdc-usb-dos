# SPDX-License-Identifier: GPL-2.0-or-later
"""Read pinned platform constants and check the DOS assembler layout."""

from pathlib import Path
import re
import sys


def header_value(source, name):
    values = re.findall(
        rf"^\s*#\s*define[ \t]+{re.escape(name)}[ \t]+(0[xX][0-9a-fA-F]+|[0-9]+)"
        r"[ \t]*(?=/\*|//|$)", source, re.M
    )
    if len(values) != 1:
        raise ValueError(f"expected one numeric {name} definition")
    return values[0]


def asm_value(layout, name):
    match = re.search(rf"^{name}[ \t]+equ[ \t]+(\S+)", layout, re.M)
    if not match:
        raise ValueError(f"missing assembler constant {name}")
    return int(match[1], 0)


def check_ring(source, layout, c_layout):
    for asm_name, header_name in (
        ("PLAT_CB_SIZE", "WIN_CBSIZE"),
        ("WIN_RING_MIN_VERSION", "WIN_RING_MIN_VERSION"),
    ):
        expected = int(header_value(source, header_name), 0)
        if asm_value(layout, asm_name) != expected:
            raise ValueError(f"{asm_name} must be {expected:#x} for this winapi.h")
    opts2 = asm_value(layout, "PLAT_CB_OPTS2")
    c_layout.write_text(f"#define PLAT_CB_OPTS2 {opts2}\n", encoding="ascii")


if __name__ == "__main__":
    header = Path(sys.argv[1]) / "src/common/winusb9x/winapi.h"
    option = sys.argv[2] if len(sys.argv) > 2 else "OPT_NOKBC"
    try:
        source = header.read_text(encoding="ascii")
        if option == "--check-ring":
            check_ring(source, Path(sys.argv[3]).read_text(encoding="ascii"), Path(sys.argv[4]))
        else:
            print(header_value(source, option))
    except (OSError, ValueError) as error:
        sys.exit(f"{header}: {error}")
