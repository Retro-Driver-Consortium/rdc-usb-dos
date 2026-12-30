# SPDX-License-Identifier: GPL-2.0-or-later
"""Generate assembler constants and validate the linked DOS module RDCULAPI.MOD.

Adapted from rdc-winhid's src/dos/mod/check-mod.py (docs/legal-provenance.md)."""
from pathlib import Path, PureWindowsPath
import re
import struct
import sys

OBJECTS = {
    "rdculapi.obj", "mod-main.obj", "mod-client.obj", "mod-evidence.obj",
    "mod-i2c.obj", "mod-mouse.obj", "mod-ptp.obj", "mod-hidwalk.obj", "mod-hidkbd.obj",
    "mod-calib.obj", "mod-inifmt.obj", "mod-rdchcrc.obj",
    "mod-screens.obj", "mod-touchhost.obj", "mod-twcfg.obj", "mod-twgest.obj", "mod-twhid.obj",
}
SERVICES = (1, 2, 3, 4, 5, 7, 8, 9)
LIMIT = 96 * 1024
CONSTANTS = ("PLAT_MOD_IF_MINOR", "PLAT_SVC_CAPS", "PLAT_SVC_PEER")


def constant(source, name):
    match = re.search(r"^#define\s+" + name + r"\s+(0x[\da-fA-F]+|\d+)",
                      source, re.M)
    if not match:
        raise ValueError("missing constant " + name)
    return int(match[1], 0)


def check(winhid, image, link_map):
    header = (winhid / "src/include/rdchmod11.h").read_text(encoding="ascii")
    minor, caps, peer = (constant(header, name) for name in CONSTANTS)
    data = image.read_bytes()
    fields = struct.unpack_from("<4sIHH11I8s", data)
    signature, revision, major, actual_minor, flags, size, base = fields[:7]
    init, poll, irq, stop, resume, imports, count, client, name = fields[7:]
    if (signature, revision, major, actual_minor, flags, size, irq, name) != (
            b"RMOD", 1, 1, minor, 0, len(data), 0, b"RDCULAPI"):
        raise ValueError("invalid flat module header")
    if base & 3:
        raise ValueError("module has unaligned base")
    if not all(64 <= offset < size for offset in (init, poll, stop, resume, client)):
        raise ValueError("entry outside module")
    expected = SERVICES + (caps, peer)
    if count != len(expected) or imports < 64 or imports + count * 8 > size:
        raise ValueError("invalid import table")
    slots = set()
    for i, service in enumerate(expected):
        actual, slot = struct.unpack_from("<II", data, imports + i * 8)
        if (actual != service or slot & 3 or slot in slots or
                not imports + count * 8 <= slot <= size - 4 or any(data[slot:slot + 4])):
            raise ValueError("unexpected import or import slot")
        slots.add(slot)

    seen = set()
    for line in link_map.read_text(encoding="ascii").splitlines():
        if not line.lstrip().startswith("Module:"):
            continue
        match = re.fullmatch(r"\s*Module:\s+(.+?)\(([^()]*)\)\s*", line)
        if not match:
            raise ValueError("unrecognized map module")
        obj, member = match.groups()
        name = PureWindowsPath(obj).name.lower()
        if name in OBJECTS:
            seen.add(name)
        else:
            raise ValueError("unexpected link input " + name + "(" + member + ")")
    if seen != OBJECTS:
        raise ValueError("missing link map objects " + ", ".join(sorted(OBJECTS - seen)))
    # record 0058, section 4: the platform's module window takes 512 KB; this is our budget
    if size > LIMIT:
        raise ValueError("image is {} bytes, limit is {}".format(size, LIMIT))
    print("RDCULAPI.MOD image size {} bytes".format(size))


def main():
    """WINHIDDIR OUTPUT.inc, or WINHIDDIR MODULE MAP"""
    if len(sys.argv) == 3:
        winhid = Path(sys.argv[1])
        source = (winhid / "src/include/rdchmod11.h").read_text(encoding="ascii")
        lines = ["%define {} {}\n".format(name, constant(source, name)) for name in CONSTANTS]
        Path(sys.argv[2]).write_text("".join(lines), encoding="ascii")
    elif len(sys.argv) == 4:
        check(Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]))
    else:
        raise ValueError("expected rdc-winhid and assembler output, or module and map")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, struct.error) as error:
        sys.exit("check-builtin-mod: " + str(error))
