"""arvec.py - the host tests of this repository's arithmetic helpers (design record
0005, section 4), their vectors and their reference arithmetic.

Written new in rdc-usb-dos; test code, not a driver of this project.

  python arvec.py header OUT.H     writes the vectors of the 32-bit test, each with
                                   its expected results, as a C header for
                                   tests/arith/ar32test.c
  python arvec.py test16 AR16.BIN  runs src/sound/rdcuar16.asm, assembled as a flat
                                   binary (nasm -f bin -DRDCU_AR_FLAT), on the 8086
                                   interpreter of i86.py against the same reference

The reference is Python's integers, exact at any width; each result is reduced to
the helper's width as two's complement. The vectors are the edge values (zero, one,
the largest and smallest of each sign and half, the halves' boundaries), every pair
of them, and pairs drawn by a seeded generator with random bit lengths, so that the
divisors fall both below and above the half width; the same vectors on every run.
Exit 0 when every check passes, 1 otherwise.
"""
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import i86  # noqa: E402

SEED = 0x52444355   # 'RDCU'


def edges(bits):
    h = bits // 2
    m = (1 << bits) - 1
    v = {0, 1, 2, 3, 5, 7, 10, 0x7F, 0x80, 0xFF, 0x100,
         (1 << h) - 1, 1 << h, (1 << h) + 1, (1 << (h - 1)) - 1, 1 << (h - 1),
         ((1 << h) - 1) << h, (1 << (bits - 1)) - 1, 1 << (bits - 1), (1 << (bits - 1)) + 1,
         m, m - 1, m - 2, m - 9, (1 << h) | 1 << (h - 1), 0x5555555555555555 & m,
         0xAAAAAAAAAAAAAAAA & m, 0x123456789ABCDEF0 & m}
    return sorted(x & m for x in v)


def randoms(bits, n, rng):
    out = []
    for _ in range(n):
        pair = []
        for _ in range(2):
            k = rng.randint(0, bits)
            x = rng.getrandbits(k) if k else 0
            if k:
                x |= 1 << (k - 1)
            pair.append(x)
        out.append(tuple(pair))
    return out


def pairs(bits, n):
    e = edges(bits)
    return [(a, b) for a in e for b in e] + randoms(bits, n, random.Random(SEED + bits))


def signed(x, bits):
    return x - (1 << bits) if x >> (bits - 1) else x


def ref(a, b, bits):
    """The helpers' results for a and b of the width: the product, the unsigned and
    the signed quotient and remainder (None for a divisor of 0), as unsigned values."""
    m = (1 << bits) - 1
    r = {'mul': (a * b) & m, 'uq': None, 'ur': None, 'sq': None, 'sr': None}
    if b:
        r['uq'], r['ur'] = a // b, a % b
        sa, sb = signed(a, bits), signed(b, bits)
        q = abs(sa) // abs(sb)
        if (sa < 0) != (sb < 0):
            q = -q
        rem = sa - q * sb
        r['sq'], r['sr'] = q & m, rem & m
    return r


def shifts(a, n):
    """__U8LS, __U8RS, __I8RS of a 64-bit a by n, the count taken modulo 64."""
    n &= 63
    m = (1 << 64) - 1
    return (a << n) & m, a >> n, (signed(a, 64) >> n) & m


# ---- the 32-bit test's header

def c64(x):
    return '0x%016XULL' % x


def header(path):
    rows = []
    for a, b in pairs(64, 1200):
        r = ref(a, b, 64)
        z = b == 0
        rows.append('{%s,%s,%s,%s,%s,%s,%s,%d}' % (
            c64(a), c64(b), c64(r['mul']), c64(r['uq'] or 0), c64(r['ur'] or 0),
            c64(r['sq'] or 0), c64(r['sr'] or 0), int(z)))
    srows = []
    rng = random.Random(SEED + 1)
    shv = edges(64) + [rng.getrandbits(64) for _ in range(24)]
    for a in shv:
        for n in list(range(64)) + [64, 65, 95, 127, 255]:
            sl, sr, sa = shifts(a, n)
            srows.append('{%s,%d,%s,%s,%s}' % (c64(a), n, c64(sl), c64(sr), c64(sa)))
    # the image's own 64-bit arithmetic (src/dos/rdcuq64.c, rdcuqdiv.c)
    qrows = []
    M = 0xFFFFFFFF
    for a, b in pairs(64, 600):
        b32 = b & M
        mul = (a * b32) & ((1 << 64) - 1)
        dq, dm = (a // b32, a % b32) if b32 else (0, 0)
        d64 = (0 if not b32 else min(a // b32, M))
        x, y = a & M, a >> 32
        md = 0 if not b32 else min(x * y // b32, M)
        qrows.append('{%s,0x%08XUL,%s,%s,0x%08XUL,0x%08XUL,0x%08XUL}' % (
            c64(a), b32, c64(mul), c64(dq), dm, d64, md))
    qsrows = []
    for a in shv:
        for n in [-1] + list(range(64)) + [64, 65, 200]:
            sl = 0 if n >= 64 else (a << n) & ((1 << 64) - 1) if n > 0 else a
            sr = 0 if n >= 64 else a >> n if n > 0 else a
            qsrows.append('{%s,%d,%s,%s}' % (c64(a), n, c64(sl), c64(sr)))
    with open(path, 'w', newline='\r\n') as f:
        f.write('/* written by tests/arith/arvec.py; not tracked */\n')
        f.write('static const struct ar64v ar64[] = {\n%s\n};\n' % ',\n'.join(rows))
        f.write('static const struct ar64s ar64s[] = {\n%s\n};\n' % ',\n'.join(srows))
        f.write('static const struct arq arq[] = {\n%s\n};\n' % ',\n'.join(qrows))
        f.write('static const struct arqs arqs[] = {\n%s\n};\n' % ',\n'.join(qsrows))
    print('arvec: %d pairs, %d shifts, %d and %d of the image\'s arithmetic, into %s'
          % (len(rows), len(srows), len(qrows), len(qsrows), path))
    return 0


# ---- the 16-bit test

def test16(path):
    fails = i86.self_test()
    code = open(path, 'rb').read()
    ent = {n: code[2 * i] | code[2 * i + 1] << 8
           for i, n in enumerate(('__U4M', '__I4M', '__U4D', '__I4D'))}
    rng = random.Random(SEED + 16)
    checks = 0
    steps = 0

    def call(name, a, b):
        nonlocal steps
        keep = {'si': rng.getrandbits(16), 'di': rng.getrandbits(16), 'bp': rng.getrandbits(16)}
        regs = dict(keep, dx=a >> 16, ax=a & 0xFFFF, cx=b >> 16, bx=b & 0xFFFF)
        c = i86.CPU(code)
        o = c.far_call(ent[name], regs)
        steps += c.steps
        return o, keep

    for a, b in pairs(32, 1500):
        r = ref(a, b, 32)
        for name in ('__U4M', '__I4M', '__U4D', '__I4D'):
            checks += 1
            div = name.endswith('D')
            exp = None
            if div:
                if b:
                    q, rm = (r['uq'], r['ur']) if name == '__U4D' else (r['sq'], r['sr'])
                    exp = (q, rm)
            else:
                exp = (r['mul'], b)
            try:
                o, keep = call(name, a, b)
            except i86.DivideError:
                if exp is None:
                    continue
                print('FAIL %s(%08X, %08X): the divide error' % (name, a, b))
                fails += 1
                continue
            except i86.Unsupported as e:
                print('FAIL %s(%08X, %08X): %s' % (name, a, b, e))
                fails += 1
                continue
            if exp is None:
                print('FAIL %s(%08X, %08X): no divide error' % (name, a, b))
                fails += 1
                continue
            got = ((o['dx'] << 16) | o['ax'], (o['cx'] << 16) | o['bx'])
            kept = all(o[k] == v for k, v in keep.items())
            if got != exp or not kept:
                print('FAIL %s(%08X, %08X): DX:AX %08X CX:BX %08X, expected %08X %08X%s'
                      % (name, a, b, got[0], got[1], exp[0], exp[1],
                         '' if kept else '; SI, DI or BP changed'))
                fails += 1
    print('ar16: %d checks on the 8086 interpreter (%d instructions), %d failures'
          % (checks, steps, fails))
    return 1 if fails else 0


def main(argv):
    if len(argv) == 3 and argv[1] == 'header':
        return header(argv[2])
    if len(argv) == 3 and argv[1] == 'test16':
        return test16(argv[2])
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv))
