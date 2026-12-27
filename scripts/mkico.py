#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Draw the program icons.

    python mkico.py OUTDIR    (run by both builds; the .rc files name the outputs)

Each ICO holds a 32 x 32 and a 16 x 16 image, the 32-pixel one first, in the
16 VGA colours with a 1-bit transparency mask, so that Windows 3.0 and NT 3.1
can load it. Our own drawings. Only the Python standard library is used.
Written new in rdc-usb-dos.
"""
import struct
import sys
from pathlib import Path

# The VGA palette in its standard order.
VGA = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0), (0, 0, 128),
       (128, 0, 128), (0, 128, 128), (192, 192, 192), (128, 128, 128),
       (255, 0, 0), (0, 255, 0), (255, 255, 0), (0, 0, 255), (255, 0, 255),
       (0, 255, 255), (255, 255, 255)]
# One letter a colour; '.' is transparent.
K, MAROON, GREEN, OLIVE, NAVY, PURPLE, TEAL, SILVER = range(8)
GREY, RED, LIME, YELLOW, BLUE, MAGENTA, CYAN, WHITE = range(8, 16)


class Canvas:
    def __init__(self, size):
        self.n = size
        self.p = [[None] * size for _ in range(size)]

    def dot(self, c, x, y):
        if 0 <= x < self.n and 0 <= y < self.n:
            self.p[y][x] = c

    def rect(self, c, x0, y0, x1, y1):
        """Filled rectangle, both corners included."""
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.dot(c, x, y)

    def box(self, fill, x0, y0, x1, y1, edge=K):
        self.rect(edge, x0, y0, x1, y1)
        self.rect(fill, x0 + 1, y0 + 1, x1 - 1, y1 - 1)

    def line(self, c, x0, y0, x1, y1):
        dx, dy = abs(x1 - x0), -abs(y1 - y0)
        sx, sy = (1 if x1 > x0 else -1), (1 if y1 > y0 else -1)
        err = dx + dy
        while True:
            self.dot(c, x0, y0)
            if (x0, y0) == (x1, y1):
                return
            twice = 2 * err
            if twice >= dy:
                err += dy
                x0 += sx
            if twice <= dx:
                err += dx
                y0 += sy

    def poly(self, fill, points, edge=K):
        """Filled polygon with its edge drawn over it; integer arithmetic."""
        pairs = list(zip(points, points[1:] + points[:1]))
        for y in range(self.n):
            cross = sorted(x1 + (y - y1) * (x2 - x1) / (y2 - y1)
                           for (x1, y1), (x2, y2) in pairs
                           if min(y1, y2) <= y < max(y1, y2))
            for a, b in zip(cross[::2], cross[1::2]):
                for x in range(self.n):
                    if a <= x <= b:
                        self.p[y][x] = fill
        if edge is not None:
            for (x1, y1), (x2, y2) in pairs:
                self.line(edge, x1, y1, x2, y2)

    def disc(self, c, x0, y0, x1, y1):
        """Filled ellipse inside the rectangle, both corners included."""
        w, h = x1 - x0 + 1, y1 - y0 + 1
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                dx, dy = 2 * (x - x0) + 1 - w, 2 * (y - y0) + 1 - h
                if dx * dx * h * h + dy * dy * w * w <= w * w * h * h:
                    self.dot(c, x, y)

    def oval(self, fill, x0, y0, x1, y1, edge=K):
        self.disc(edge, x0, y0, x1, y1)
        self.disc(fill, x0 + 1, y0 + 1, x1 - 1, y1 - 1)

    def art(self, x, y, rows):
        """Hand-placed pixels: a letter a colour, a space leaves what is there."""
        code = dict(zip('KmgoNpTSDRLYBFCW', range(16)))
        for j, row in enumerate(rows):
            for i, ch in enumerate(row):
                if ch != ' ':
                    self.dot(None if ch == '.' else code[ch], x + i, y + j)


def image(grid):
    """Pack one bottom-up 4-bit DIB with a DWORD-aligned AND mask."""
    size = len(grid)
    xor_stride = (size * 4 + 31) // 32 * 4
    and_stride = (size + 31) // 32 * 4
    xor = bytearray()
    mask = bytearray()
    for row in reversed(grid):
        packed = bytearray(xor_stride)
        clear = bytearray(and_stride)
        for x, colour in enumerate(row):
            if colour is None:
                clear[x // 8] |= 0x80 >> (x % 8)
            else:
                packed[x // 2] |= colour << (0 if x % 2 else 4)
        xor.extend(packed)
        mask.extend(clear)
    header = struct.pack('<IiiHHIIiiII', 40, size, size * 2, 1, 4, 0,
                         len(xor) + len(mask), 0, 0, 0, 0)
    palette = b''.join(bytes((b, g, r, 0)) for r, g, b in VGA)
    return header + palette + xor + mask


def icon(draw):
    """An ICO file: the 32-pixel image first, then the 16-pixel one."""
    images = []
    for size in (32, 16):
        canvas = Canvas(size)
        draw[size](canvas)
        images.append((size, image(canvas.p)))
    offset = 6 + 16 * len(images)
    directory = struct.pack('<HHH', 0, 1, len(images))
    for size, data in images:
        directory += struct.pack('<BBBBHHII', size, size, 16, 0, 1, 4, len(data), offset)
        offset += len(data)
    return directory + b''.join(data for _, data in images)


def box32(c):
    """An open Setup box, lower half of the icon."""
    c.poly(OLIVE, [(2, 17), (8, 13), (25, 13), (30, 17), (23, 20), (4, 20)])
    c.poly(YELLOW, [(2, 17), (22, 17), (22, 30), (2, 30)])
    c.rect(OLIVE, 3, 27, 21, 29)
    c.poly(OLIVE, [(22, 17), (30, 14), (30, 26), (22, 30)])


def box16(c):
    c.poly(OLIVE, [(1, 8), (4, 6), (12, 6), (14, 8)])
    c.box(YELLOW, 1, 8, 11, 15)
    c.rect(OLIVE, 2, 13, 10, 14)
    c.poly(OLIVE, [(11, 8), (14, 6), (14, 13), (11, 15)])


def setup32(c):
    # a USB plug rising out of the box
    c.poly(OLIVE, [(2, 17), (8, 13), (25, 13), (30, 17), (23, 20), (4, 20)])
    c.box(SILVER, 11, 1, 20, 9)
    c.line(WHITE, 12, 2, 12, 8)
    c.line(GREY, 19, 2, 19, 8)
    c.rect(K, 13, 3, 14, 5)
    c.rect(K, 17, 3, 18, 5)
    c.box(TEAL, 8, 9, 23, 19)
    c.line(CYAN, 9, 10, 21, 10)
    c.line(CYAN, 9, 10, 9, 17)
    c.line(NAVY, 22, 11, 22, 18)
    c.poly(YELLOW, [(2, 17), (22, 17), (22, 30), (2, 30)])
    c.rect(OLIVE, 3, 27, 21, 29)
    c.poly(OLIVE, [(22, 17), (30, 14), (30, 26), (22, 30)])
    c.line(WHITE, 3, 18, 20, 18)
    c.box(WHITE, 6, 20, 18, 25)
    c.line(TEAL, 8, 22, 16, 22)
    c.line(GREY, 8, 23, 13, 23)


def setup16(c):
    c.poly(OLIVE, [(1, 8), (4, 6), (12, 6), (14, 8)])
    c.art(4, 0, ['  KKKKK ',
                 '  KSKSK ',
                 '  KSSSK ',
                 'KKKKKKKK',
                 'KCCCCCTK',
                 'KCTTTTTK',
                 'KCTTTTTK',
                 'KCTTTTTK'])
    c.box(YELLOW, 1, 8, 11, 15)
    c.rect(OLIVE, 2, 13, 10, 14)
    c.poly(OLIVE, [(11, 8), (14, 6), (14, 13), (11, 15)])
    c.rect(WHITE, 3, 10, 9, 11)


def camera32(c):
    c.box(GREY, 9, 5, 21, 10)
    c.line(SILVER, 10, 6, 20, 6)
    c.box(RED, 3, 6, 7, 10)
    c.box(SILVER, 1, 9, 30, 27)
    c.line(WHITE, 2, 10, 29, 10)
    c.line(WHITE, 2, 10, 2, 26)
    c.rect(GREY, 2, 22, 29, 26)
    c.box(YELLOW, 23, 12, 28, 15)
    c.oval(SILVER, 7, 9, 23, 25)
    c.oval(NAVY, 9, 11, 21, 23)
    c.oval(BLUE, 11, 13, 19, 21)
    c.disc(NAVY, 13, 15, 17, 19)
    c.rect(WHITE, 12, 14, 13, 15)
    c.dot(CYAN, 14, 14)


def camera16(c):
    c.box(GREY, 4, 2, 11, 5)
    c.box(SILVER, 0, 4, 15, 13)
    c.rect(GREY, 1, 11, 14, 12)
    c.rect(RED, 2, 3, 3, 3)
    c.rect(YELLOW, 12, 6, 13, 7)
    c.art(4, 5, [' KKKKKK ',
                 'KNNNNNNK',
                 'KNWBBBNK',
                 'KNBBNBNK',
                 'KNBNNBNK',
                 'KNBBBBNK',
                 'KNNNNNNK',
                 ' KKKKKK '])


def mixer32(c):
    c.box(SILVER, 1, 2, 30, 29)
    c.line(WHITE, 2, 3, 29, 3)
    c.line(WHITE, 2, 3, 2, 28)
    c.line(GREY, 29, 4, 29, 28)
    c.line(GREY, 3, 28, 29, 28)
    for x, y, colour in ((7, 8, RED), (15, 17, LIME), (23, 12, CYAN)):
        for tick in range(7, 26, 4):
            c.line(GREY, x - 3, tick, x + 4, tick)
        c.rect(K, x, 6, x + 1, 26)
        c.box(colour, x - 3, y, x + 4, y + 5)
        c.line(K, x - 2, y + 2, x + 3, y + 2)


def mixer16(c):
    c.box(SILVER, 0, 0, 15, 15)
    for x, y, colour in ((2, 3, RED), (7, 9, LIME), (12, 6, CYAN)):
        c.line(K, x + 1, 2, x + 1, 13)
        c.box(colour, x - 1, y - 1, x + 2, y + 2)
        c.rect(colour, x, y, x + 1, y + 1)


def tree32(c):
    # the hub at the top left, three devices below it
    c.rect(GREY, 6, 9, 7, 27)
    for y in (13, 20, 27):
        c.rect(GREY, 6, y - 1, 16, y)
    c.box(CYAN, 2, 2, 19, 9)
    c.line(WHITE, 3, 3, 17, 3)
    c.rect(K, 5, 6, 6, 7)
    c.rect(K, 9, 6, 10, 7)
    c.rect(K, 13, 6, 14, 7)
    for y in (10, 17, 24):
        c.box(BLUE, 16, y, 29, y + 6)
        c.line(CYAN, 17, y + 1, 27, y + 1)
        c.line(WHITE, 19, y + 3, 24, y + 3)


def tree16(c):
    c.line(GREY, 3, 4, 3, 13)
    for y in (7, 13):
        c.line(GREY, 4, y, 8, y)
    c.box(CYAN, 1, 0, 10, 4)
    for y in (5, 11):
        c.box(BLUE, 8, y, 15, y + 4)
        c.line(CYAN, 9, y + 1, 13, y + 1)


def wheel32(c):
    # a mouse with a marked wheel, and the scroll arrows beside it
    c.oval(SILVER, 2, 2, 20, 30)
    c.line(K, 3, 13, 19, 13)
    c.line(K, 11, 3, 11, 13)
    c.line(WHITE, 4, 17, 4, 21)
    c.line(WHITE, 4, 11, 4, 10)
    c.line(WHITE, 5, 8, 7, 5)
    c.line(GREY, 18, 17, 18, 22)
    c.line(GREY, 17, 24, 15, 27)
    c.box(YELLOW, 9, 5, 13, 12)
    for y in (7, 9):
        c.line(OLIVE, 10, y, 12, y)
    c.poly(BLUE, [(26, 3), (30, 10), (22, 10)])
    c.poly(BLUE, [(22, 20), (30, 20), (26, 27)])


def wheel16(c):
    c.oval(SILVER, 0, 0, 9, 15)
    c.line(K, 1, 7, 8, 7)
    c.box(YELLOW, 3, 1, 6, 6)
    c.art(9, 2, ['   K   ',
                 '  KBK  ',
                 ' KBBBK ',
                 ' KKKKK ',
                 '       ',
                 '       ',
                 '       ',
                 ' KKKKK ',
                 ' KBBBK ',
                 '  KBK  ',
                 '   K   '])


def uninstall32(c):
    # the Setup box with a red cross over it
    box32(c)
    c.line(WHITE, 3, 18, 20, 18)
    cross = [(13, 3), (16, 1), (21, 6), (26, 1), (29, 3), (25, 9),
             (29, 15), (26, 18), (21, 12), (16, 18), (13, 15), (18, 9)]
    c.poly(RED, cross)


def uninstall16(c):
    box16(c)
    c.art(7, 0, ['KK     KK',
                 'KRK   KRK',
                 ' KRK KRK ',
                 '  KRKRK  ',
                 '   KRK   ',
                 '  KRKRK  ',
                 ' KRK KRK ',
                 'KRK   KRK',
                 'KK     KK'])


def helper32(c):
    # the plain icon of a program without a window: a chip
    for x in (9, 14, 19):
        c.box(SILVER, x, 2, x + 3, 7)
        c.box(SILVER, x, 24, x + 3, 29)
        c.box(SILVER, 2, x, 7, x + 3)
        c.box(SILVER, 24, x, 29, x + 3)
    c.box(GREY, 6, 6, 25, 25)
    c.line(SILVER, 7, 7, 24, 7)
    c.line(SILVER, 7, 7, 7, 24)
    c.box(TEAL, 10, 10, 21, 21)
    c.disc(WHITE, 12, 12, 14, 14)


def helper16(c):
    for x in (5, 9):
        c.rect(K, x, 0, x + 1, 15)
        c.rect(K, 0, x, 15, x + 1)
    c.box(GREY, 2, 2, 13, 13)
    c.box(TEAL, 5, 5, 10, 10)
    c.dot(WHITE, 6, 6)


ICONS = {
    'setup.ico': {32: setup32, 16: setup16},
    'camera.ico': {32: camera32, 16: camera16},
    'mixer.ico': {32: mixer32, 16: mixer16},
    'tree.ico': {32: tree32, 16: tree16},
    'wheel.ico': {32: wheel32, 16: wheel16},
    'uninstall.ico': {32: uninstall32, 16: uninstall16},
    'helper.ico': {32: helper32, 16: helper16},
}


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent
    out.mkdir(parents=True, exist_ok=True)
    out.mkdir(parents=True, exist_ok=True)
    for name in sorted(ICONS):
        (out / name).write_bytes(icon(ICONS[name]))
        print(name)


if __name__ == '__main__':
    main()
