"""Check the linked DOS serial view against record 0047's budgets."""
import argparse
import re
import struct
from pathlib import Path
from runpy import run_path

DOS_TOOL = run_path(str(Path(__file__).with_name("check-dos-tool.py")))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("link_map", type=Path)
    args = parser.parse_args()
    try:
        data = args.exe.read_bytes()
        link_map = args.link_map.read_text(encoding="ascii")
        header, minimum, _ = DOS_TOOL["mz_image"](data)
        load = DOS_TOOL["check_startup_shrink"](data, header, link_map)
        image = DOS_TOOL["paragraphs"](len(data) - header * 16)
        stack = re.search(r"^STACK\s+STACK\s+DGROUP\s+\S+\s+([0-9a-f]+)$", link_map, re.M | re.I)
        if not stack or not 0 < int(stack[1], 16) <= 4096 or not image <= load <= image + minimum * 16:
            raise ValueError("unexpected stack or MZ allocation")
        if re.search(r"\b_dos_allocmem_", link_map):
            raise ValueError("unexpected DOS workspace allocator")
        seg, off = DOS_TOOL["address"](link_map, "__amblksiz")
        chunk, = struct.unpack_from("<H", data, (header + seg) * 16 + off)
        # Allow both CRT startup arenas as for RDCUTRDO. Main disables heap growth.
        retained = load + 2 * chunk + DOS_TOOL["DOS_OVERHEAD"]
    except (OSError, ValueError, struct.error) as exc:
        parser.exit(1, f"RDCUSERP budget check: {exc}\n")
    print(f"RDCUSERP.EXE: {len(data)}/32768 file bytes, {retained}/65536 bytes after startup, "
          f"{int(stack[1], 16)}/4096 stack bytes")
    return int(len(data) > 32768 or retained > 65536)


if __name__ == "__main__":
    raise SystemExit(main())
