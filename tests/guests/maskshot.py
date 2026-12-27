"""Screendump with the key-entry box blacked out: the raw dump (PPM) is
written, masked in memory, deleted, and only the masked picture kept (PNG).

  maskshot.py PORT OUT.png
"""
import json
import os
import socket
import struct
import sys
import zlib

BOX = (205, 195, 600, 250)   # x0, y0, x1, y1 of the Product Identification Number box


def dump(port, path, timeout=60):
    s = socket.create_connection(("127.0.0.1", port), 5)
    s.settimeout(timeout)
    f = s.makefile("rwb")
    f.readline()
    for c in ({"execute": "qmp_capabilities"},
              {"execute": "screendump", "arguments": {"filename": os.path.abspath(path),
                                                     "format": "ppm"}}):
        f.write((json.dumps(c) + "\n").encode())
        f.flush()
        while True:
            r = json.loads(f.readline())
            if "return" in r or "error" in r:
                break
    s.close()


def main():
    port, out = int(sys.argv[1]), sys.argv[2]
    raw = out + ".raw.ppm"
    try:
        dump(port, raw)
        b = open(raw, "rb").read()
    finally:
        if os.path.exists(raw):
            os.remove(raw)
    # P6 / W H / 255 / pixels
    parts = b.split(b"\n", 3)
    assert parts[0] == b"P6", parts[0]
    w, h = map(int, parts[1].split())
    px = bytearray(parts[3][:w * h * 3])
    x0, y0, x1, y1 = BOX
    for y in range(max(0, y0), min(h, y1)):
        px[(y * w + x0) * 3:(y * w + min(w, x1)) * 3] = bytes((min(w, x1) - x0) * 3)
    rows = b"".join(b"\0" + bytes(px[y * w * 3:(y + 1) * w * 3]) for y in range(h))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + \
        chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")
    open(out, "wb").write(png)
    print("masked dump %dx%d written; raw deleted: %s" % (w, h, not os.path.exists(raw)))


if __name__ == "__main__":
    main()
