"""check-imports.py - the import check (roadmap task 0.13, question 17): each VxD and
each 16-bit Windows module the build makes uses only what its tracked list allows.

  python scripts/check-imports.py [--lists DIR] [--flavour NAME] BINARY...
  python scripts/check-imports.py --report BINARY...
  python scripts/check-imports.py --self-test [--lists DIR] [--work DIR] [--maps DIR] BINARY...

Written new in rdc-usb-dos, in Python so that the Windows build (scripts/build.ps1)
and the Linux build (scripts/build.sh) run the same check. The approach and the
lists' row format are those of rdc-usb-windows's scripts/check-imports.ps1 and
scripts/imports/README.md (a list per binary, rows MODULE!SYMBOL FLAVOURS notes, a
VxD's service calls found as the INT 20h the loader patches, an NE module's imports
read from its relocation records, a failure on anything not read); no code of it is
copied. The layouts read are the LE and NE executable formats as Microsoft documents
them (the LE header, object table, object page map and fixup records; the NE header,
segment table, module-reference table, imported-names table and relocation records);
each field used is named where it is read.

A binary's list is scripts/imports/<file name in lower case>-<kind>.allow, the kind
x86 for an LE image (a VxD) and win16 for an NE image; the format is in
scripts/imports/README.md.

An LE image has no import table: a VxD calls VMM and other VxDs by INT 20h (CD 20)
followed by a dword, the service in its low word (bit 15 the jump form) and the
device id in its high word, which VMM patches into a direct call when it first runs.
Every object of the image is laid out from its pages, every fixup record is read and
checked, and every CD 20 whose two bytes no fixup writes is a service call,
VXD!DDDD.SSSS. A byte scan finds a superset of the calls, and nothing about the code
around a hit decides what it is: a hit that is no call is a SCAN row of the list,
with the bytes a person read it in (le_services()). An NE image's imports are
its segments' relocation records of the import kinds, MODULE!#ordinal or MODULE!NAME;
every record is read and checked, its places too: the offset it writes at, and each
offset of its chain where it is not additive, must leave the bytes it writes inside
its segment's data, and a chain must end (design record 0005, section 5.1).

It fails closed: a binary with no list, an image of a format it does not read, an
image whose tables do not hold together, a list row it cannot read or given twice,
are failures. --report prints what each image uses and checks nothing (how a list is
drafted). --self-test plants a call or an import a list does not hold into copies of
the binaries given, and other faults, and fails unless the check refuses each one.
Exit 0 when every binary is within its list (or every self-test case behaves), 1
otherwise.
"""
import hashlib
import os
import re
import shutil
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


class Refused(Exception):
    pass


def u8(b, o):
    if o < 0 or o + 1 > len(b):
        raise Refused('read past the end of the file at offset 0x%X' % o)
    return b[o]


def u16(b, o):
    if o < 0 or o + 2 > len(b):
        raise Refused('read past the end of the file at offset 0x%X' % o)
    return struct.unpack_from('<H', b, o)[0]


def s16(b, o):
    v = u16(b, o)
    return v - 0x10000 if v & 0x8000 else v


def u32(b, o):
    if o < 0 or o + 4 > len(b):
        raise Refused('read past the end of the file at offset 0x%X' % o)
    return struct.unpack_from('<I', b, o)[0]


def kind_of(b):
    """'LE', 'NE', or the reason the image is not read."""
    if len(b) < 0x40 or b[0:2] != b'MZ':
        return 'not an MZ image'
    off = u32(b, 0x3C)
    if off + 2 > len(b) or off < 0x40:
        return 'an MZ image with no new header (a DOS program)'
    sig = bytes(b[off:off + 2])
    if sig in (b'LE', b'NE'):
        return sig.decode()
    return 'an image of signature %r, which this check does not read' % sig


# ---- LE: the service calls of a VxD

# the source types of an LE fixup record and the bytes each writes
LE_SRC_SIZE = {0x00: 1, 0x02: 2, 0x03: 4, 0x05: 2, 0x06: 6, 0x07: 4, 0x08: 4}


def le_fixups(b, start, end, objsize, nobj, pagesize, k, npages, pointed=None, code=None):
    """The fields a page's fixup records write, as (offset in the object, size).
    Every record is read whole and checked: a source type or flag the format does not
    define, a target that is not an object of this image, a field outside the page's
    object, or a record running past the page's records, refuses the image; so does a
    fixup to an imported module or through the entry table, tables this check does not
    read. A target offset below its object is taken only where CODE, the object's bytes,
    shows the field to be the table of an indexed operand. POINTED, when given, takes each (object, offset) a record points at."""
    out = []
    p = start
    while p < end:
        at = p
        src = u8(b, p)
        flags = u8(b, p + 1)
        p += 2
        where = 'the fixup record at file offset 0x%X' % at
        if src & 0x0F not in LE_SRC_SIZE or src & 0xC0:
            raise Refused('%s: source type 0x%02X' % (where, src))
        size = LE_SRC_SIZE[src & 0x0F]
        if src & 0x20:              # a source list: the count here, the offsets at the end
            count = u8(b, p)
            p += 1
            if count == 0:
                raise Refused('%s: an empty source list' % where)
            offsets = None
        else:
            offsets = [s16(b, p)]
            p += 2
        target = flags & 0x03
        if target == 3:
            raise Refused('%s: a target through the entry table' % where)
        if target != 0:
            raise Refused('%s: an import fixup, which a VxD read here does not have' % where)
        if flags & 0x88:
            raise Refused('%s: target flags 0x%02X' % (where, flags))
        if flags & 0x40:
            obj = u16(b, p)
            p += 2
        else:
            obj = u8(b, p)
            p += 1
        if not 1 <= obj <= nobj:
            raise Refused('%s: object %d of %d' % (where, obj, nobj))
        biased = 0
        if src & 0x0F != 0x02:      # a selector fixup carries no offset
            if flags & 0x10:
                tgt = u32(b, p)
                p += 4
            else:
                tgt = u16(b, p)
                p += 2
            # table[x - K] is compiled as a table base K entries below the table, which
            # may lie below its object: a 32-bit offset that wraps, by 1 MB at most.
            # It names no byte, so it is no address pointed at.
            if flags & 0x10 and tgt >= 0xFFF00000 and src & 0x0F == 0x07:
                biased = tgt
            if tgt > objsize[obj] and not biased:
                raise Refused('%s: offset 0x%X past object %d' % (where, tgt, obj))
            if pointed is not None and not biased:
                pointed.add((obj, tgt))
        if flags & 0x04:            # an additive value
            p += 4 if flags & 0x20 else 2
        if offsets is None:
            offsets = []
            for _ in range(count):
                offsets.append(s16(b, p))
                p += 2
        if p > end:
            raise Refused('%s runs past the page\'s records' % where)
        for o in offsets:
            pos = k * pagesize + o
            if o <= -size or o >= pagesize or pos < 0 or pos + size > npages * pagesize:
                raise Refused('%s writes outside its page\'s object' % where)
            # [index*scale + base32]: ModRM 00 reg 100, SIB with base 101 and an index
            if biased and not (code is not None and pos >= 2 and code[pos - 2] & 0xC7 == 0x04
                               and code[pos - 1] & 0x07 == 0x05 and code[pos - 1] & 0x38 != 0x20):
                raise Refused('%s: offset 0x%X past object %d' % (where, biased, obj))
            out.append((pos, size))
    return out


# A byte scan finds a superset of the service calls: CD 20 also turns up inside other
# instructions. Nothing about the code around a hit decides what it is. A hit that is no
# service the list allows must be a SCAN row of the image's list, written by a person who
# read the bytes (scripts/imports/README.md), and the row holds only as le_services() says.

# The line the build adds to a linker map, naming the image the map describes
MAP_IMAGE_LINE = "Image SHA-256: "


def map_matches(text, image):
    """Whether the map TEXT names the bytes IMAGE as its own, once."""
    named = [line[len(MAP_IMAGE_LINE):] for line in text.splitlines() if line.startswith(MAP_IMAGE_LINE)]
    return named == [hashlib.sha256(image).hexdigest()]


def map_symbols(text):
    """The symbols of a JWlink map, {object number: [(offset, name)]} in offset order,
    from its memory map lines "OOOO:XXXXXXXX[*+] name"."""
    result = {}
    for line in text.splitlines():
        found = re.match(r"([0-9a-fA-F]{4}):([0-9a-fA-F]{8})[*+ ] +(\S+)", line)
        if found:
            result.setdefault(int(found.group(1), 16), []).append((int(found.group(2), 16), found.group(3)))
    return {number: sorted(symbols) for number, symbols in result.items()}


def le_hits(b):
    """Each CD 20 of an LE image whose two bytes no fixup writes, as (the service it would
    call, 'VXD!DDDD.SSSS', object number, offset in the object, the object's bytes, and a
    function giving an object offset's file offset, None on a page of zeros), and notes. Where the file does not tell the service, the name says why and no list row
    allows it: '+fixup', a fixup writes in the dword; '+cut', the object ends in it."""
    le = u32(b, 0x3C)

    def h(o):
        return u32(b, le + o)
    if le + 0xB0 > len(b):
        raise Refused('the LE header runs past the end of the file')
    if b[le + 2] != 0 or b[le + 3] != 0:
        raise Refused('not little-endian')
    if h(0x04) != 0:
        raise Refused('format level %d' % h(0x04))
    npages, pagesize, lastpage = h(0x14), h(0x28), h(0x2C)
    objtab, nobj, pagemap = le + h(0x40), h(0x44), le + h(0x48)
    fixpages, fixrecs = le + h(0x68), le + h(0x6C)
    nimpmods, datapages = h(0x74), h(0x80)
    if not 16 <= pagesize <= 0x10000 or npages > 0x10000 or not 1 <= nobj <= 1024:
        raise Refused('page size %d, %d pages, %d objects' % (pagesize, npages, nobj))
    if npages and not 1 <= lastpage <= pagesize:
        raise Refused('the last page holds %d bytes' % lastpage)
    if nimpmods:
        raise Refused('an import module table of %d modules' % nimpmods)
    fp = [u32(b, fixpages + 4 * i) for i in range(npages + 1)]
    if any(fp[i] < fp[i - 1] for i in range(1, len(fp))) or fixrecs + fp[-1] > len(b):
        raise Refused('the fixup page table')
    objsize = [0] + [u32(b, objtab + 24 * i) for i in range(nobj)]
    owner = {}
    hits, notes = [], []
    for o in range(1, nobj + 1):
        t = objtab + 24 * (o - 1)
        first, count = u32(b, t + 12), u32(b, t + 16)
        if count == 0:
            continue
        if first < 1 or first + count - 1 > npages:
            raise Refused('object %d\'s pages' % o)
        img = bytearray(count * pagesize)
        fixed = bytearray(count * pagesize)
        places = [None] * count         # where each page's bytes stand in the file
        for k in range(count):
            page = first + k
            if page in owner:
                raise Refused('page %d in objects %d and %d' % (page, owner[page], o))
            owner[page] = o
            e = pagemap + 4 * (page - 1)
            # the LE page map entry: the data page's number in three bytes, high byte
            # first, then its type (0 the file's bytes, 3 a page of zeros)
            num = (u8(b, e) << 16) | (u8(b, e + 1) << 8) | u8(b, e + 2)
            typ = u8(b, e + 3)
            if typ == 0:
                if not 1 <= num <= npages:
                    raise Refused('page %d maps to data page %d' % (page, num))
                src = datapages + (num - 1) * pagesize
                n = lastpage if num == npages else pagesize
                if src + n > len(b):
                    raise Refused('page %d runs past the end of the file' % page)
                img[k * pagesize:k * pagesize + n] = b[src:src + n]
                places[k] = src, n
            elif typ != 3:
                raise Refused('page %d is of type %d, not the file\'s bytes' % (page, typ))
            for pos, size in le_fixups(b, fixrecs + fp[page - 1], fixrecs + fp[page], objsize,
                                       nobj, pagesize, k, count, code=img):
                fixed[pos:pos + size] = b'\x01' * size
        def place(x, places=places):
            page = places[x // pagesize]
            # nothing past what the last page holds is the file's
            return None if page is None or x % pagesize >= page[1] else page[0] + x % pagesize
        # the object ends at its own size: what pads its last page is no part of it
        del img[objsize[o]:], fixed[objsize[o]:]
        under = 0
        i = img.find(b'\xCD\x20')
        while i >= 0:
            # a fixup over CD or 20 means they are not what is loaded; one over the
            # dword alone leaves the interrupt, and the hit counts
            if any(fixed[i:i + 2]):
                under += 1
            else:
                svc, dev = struct.unpack('<HH', bytes(img[i + 2:i + 6]).ljust(4, b'\0'))
                call = 'VXD!%04X.%04X' % (dev, svc & 0x7FFF)
                if i + 6 > len(img):
                    call += '+cut'
                elif any(fixed[i + 2:i + 6]):
                    call += '+fixup'
                hits.append((call, o, i, img, place))
            i = img.find(b'\xCD\x20', i + 1)
        if under:
            notes.append('object %d: %d CD 20 under a fixup, not calls' % (o, under))
    return hits, notes


# The package ID an enhanced mode image carries is a hash of the sources: any of its
# bytes may read CD 20, and none of them is code. The link map names where it stands.
PACKAGE_SYMBOL, PACKAGE_BYTES = '_rdcu_vxd_package', 32


def package_span(text):
    """(object number, offset) of the package ID by the link map TEXT, or None."""
    found = [(number, offset) for number, symbols in map_symbols(text).items()
             for offset, name in symbols if name == PACKAGE_SYMBOL]
    return found[0] if len(found) == 1 else None


def map_read(path, maps=None, any_map=False):
    """The text of the image's link map, or None where there is no map or the map names
    other bytes. any_map takes the map unnamed: the release check holds each map to its
    image afterwards (rdcu-package.py, check_map), and its altered copies keep the
    package ID where the map of the image they were made from says."""
    mapped = map_path(path, maps)
    if not os.path.isfile(mapped):
        return None
    with open(mapped, encoding='ascii', errors='replace') as f:
        text = f.read()
    if not any_map:
        with open(path, 'rb') as f:
            if not map_matches(text, f.read()):
                return None
    return text


def map_span(path, maps=None, any_map=False):
    """package_span() of the image's link map, or None (map_read())."""
    text = map_read(path, maps, any_map)
    return None if text is None else package_span(text)


def map_starts(path, maps=None, any_map=False):
    """{(object number, offset): name} of the image's link map's symbols (map_read())."""
    text = map_read(path, maps, any_map)
    if text is None:
        return {}
    return {(number, offset): name for number, symbols in map_symbols(text).items()
            for offset, name in symbols}


def near_target(call, obj, at, img, starts):
    """The symbol a backward near call or jump goes to whose displacement begins with the
    CD 20 at OBJ:AT, or None. It is one only where the byte before is E8 or E9, no fixup
    writes in the displacement, the displacement is from -1 MB to -1, and it leads to a
    symbol of the same object by the image's own link map: a displacement may read CD 20,
    and which one does changes with the code's layout. Backward only: the two bytes after
    CD 20 then read FFF0h or more, a service number no VxD has, so that no service call is
    ever taken for a displacement, whatever stands before it."""
    if not starts or call.endswith(('+fixup', '+cut')) or at < 1 or at + 4 > len(img) or img[at - 1] not in (0xE8, 0xE9):
        return None
    disp = struct.unpack('<i', bytes(img[at:at + 4]))[0]
    target = at + 4 + disp
    return starts.get((obj, target)) if -0x100000 <= disp < 0 and target >= 0 else None


def in_package(span, obj, at):
    """Whether both bytes of a CD 20 at OBJ:AT lie in the package ID."""
    return span is not None and obj == span[0] and span[1] <= at and at + 2 <= span[1] + PACKAGE_BYTES


def le_services(b, scan=None, span=None, starts=None):
    """The service calls of an LE image: a list of 'VXD!DDDD.SSSS' (one per call), and
    notes. SCAN is a list's SCAN rows, {key: proof bytes}. A hit is left out as
    documented only where the image has one hit of the row's key, the file holds the
    row's proof bytes once, and that hit stands in them: every one of the bytes it
    reads in the object is that one copy's in the file. A hit whose two bytes lie in the
    package ID at SPAN (package_span()) is none, and neither is one that is a near call's
    displacement (near_target(), STARTS as map_starts()); a note names each. Every other
    hit is a call."""
    hits, notes = le_hits(b)
    ident = [hit for hit in hits if in_package(span, hit[1], hit[2])]
    if ident:
        hits = [hit for hit in hits if not in_package(span, hit[1], hit[2])]
        notes.append('%d CD 20 in the package ID, not calls' % len(ident))
    times = {}                  # a SCAN row's hit is the only one of its key, near calls counted
    for call, *_ in hits:
        times[call.split('+')[0]] = times.get(call.split('+')[0], 0) + 1
    near = [(hit, near_target(hit[0], hit[1], hit[2], hit[3], starts)) for hit in hits]
    hits = [hit for hit, name in near if name is None]
    notes.extend('object %d offset 0x%X: CD 20 in the displacement of a near call to %s, not a call'
                 % (hit[1], hit[2], name) for hit, name in near if name is not None)
    calls, documented = [], 0
    for call, o, i, img, place in hits:
        proof = (scan or {}).get(key(call.split('+')[0]))
        if proof is not None and times[call.split('+')[0]] == 1:
            at = i - proof.find(b'\xCD\x20')
            first = bytes(b).find(proof)
            if at >= 0 and img[at:at + len(proof)] == proof and first >= 0 and bytes(b).find(proof, first + 1) < 0 \
                    and all(place(at + n) == first + n for n in range(len(proof))):
                documented += 1
                continue
        calls.append(call)
    if documented:
        notes.append('%d documented byte match(es), not calls' % documented)
    return calls, notes


def describe_hits(path, keys, maps=None, any_map=False):
    """For a refusal: a line for each CD 20 of the image at PATH whose key is in KEYS,
    with what a person needs to read it: the symbol, the offset and the bytes around."""
    b = open(path, 'rb').read()
    symbols = {}
    mapped = map_path(path, maps)
    if os.path.isfile(mapped):
        with open(mapped, encoding='ascii', errors='replace') as f:
            text = f.read()
        if map_matches(text, b):
            symbols = map_symbols(text)
    lines = []
    span, starts = map_span(path, maps, any_map), map_starts(path, maps, any_map)
    for call, o, i, img, _ in le_hits(b)[0]:
        if key(call) not in keys or in_package(span, o, i) or near_target(call, o, i, img, starts):
            continue
        before = [s for s in symbols.get(o, ()) if s[0] <= i]
        where = '%s+0x%X' % (before[-1][1], i - before[-1][0]) if before else 'no symbol'
        lines.append('%s: object %d offset 0x%X, %s; bytes %s [%s] %s' % (
            call, o, i, where, bytes(img[max(i - 8, 0):i]).hex(' ').upper(),
            bytes(img[i:i + 6]).hex(' ').upper(), bytes(img[i + 6:i + 14]).hex(' ').upper()))
    return lines


def service_difference(path, lists, maps=None):
    """The rule of an enhanced mode image, at link time and at release: its service calls
    are those of its list, none more and none less, a SCAN row's hit left out. Returns
    None, or what differs. A link map of the folder maps that is missing or names no
    symbol is refused first (ValueError): without its symbols the two bytes in a near
    call's displacement read as a call, and the difference reported would be untrue."""
    if maps is not None:
        mapped = map_path(path, maps)
        if not os.path.isfile(mapped):
            raise ValueError('%s: its link map is missing' % os.path.basename(path))
        with open(mapped, encoding='ascii', errors='replace') as f:
            if not map_symbols(f.read()):
                raise ValueError('%s: its link map names no symbol' % os.path.basename(path))
    listed = list_path(lists, path, 'x86')
    allowed, scan = parse_list(listed, 'all')
    _, used, notes = read_image(path, maps=maps, scan=scan, any_map=True)
    for note in notes:
        if 'near call' in note:
            print('  %s: %s' % (os.path.basename(path), note))
    used = {key(call) for call in used}
    if used == allowed:
        return None
    lines = ['%s!%s is in the list and not in the image' % k for k in sorted(allowed - used)]
    lines += describe_hits(path, used - allowed, maps, any_map=True)
    return '\n  '.join([''] + lines)


def le_fixture(*objects, fixups=(), page=0x1000):
    """An LE image of the given objects, one page each, for the tests. fixups are 32-bit
    offset fixups of the first page: the offsets they write at, or (at, target, type) for
    one with a 32-bit target."""
    n, le = len(objects), 0x40
    objtab = 0xB0
    pagemap = objtab + 24 * n
    fixpages = pagemap + 4 * n
    records = b''.join(struct.pack('<BBhBI', at[2], 0x10, at[0], 1, at[1]) if isinstance(at, tuple)
                       else struct.pack('<BBhBH', 7, 0, at, 1, 0) for at in fixups)
    fixrecs = fixpages + 4 * (n + 1)
    data = le + fixrecs + len(records)
    b = bytearray(data + page * n)
    b[:2], b[le:le + 2] = b'MZ', b'LE'
    struct.pack_into('<I', b, 0x3C, le)
    for at, value in ((0x14, n), (0x28, page), (0x2C, page), (0x40, objtab), (0x44, n), (0x48, pagemap),
                      (0x68, fixpages), (0x6C, fixrecs), (0x80, data)):
        struct.pack_into('<I', b, le + at, value)
    for i in range(1, n + 1):
        struct.pack_into('<I', b, le + fixpages + 4 * i, len(records))
    b[le + fixrecs:data] = records
    for i, content in enumerate(objects):
        struct.pack_into('<I', b, le + objtab + 24 * i, len(content))
        struct.pack_into('<II', b, le + objtab + 24 * i + 12, i + 1, 1)
        b[le + pagemap + 4 * i + 2] = i + 1
        b[data + page * i:data + page * i + len(content)] = content
    return bytes(b)


def below_refused(operand, target=0xFFFC0000, source=7):
    """Is an image refused whose one fixup writes TARGET after the OPERAND bytes?"""
    fix = (len(operand), target, source)
    try:
        le_hits(le_fixture(operand + bytes(8), fixups=(fix,)))
    except Refused:
        return True
    return False


def below_planted(work):
    """A call is planted into an image holding such a table base as into any other."""
    src, dst = os.path.join(work, 'below.386'), os.path.join(work, 'below-planted.386')
    code = bytearray(0x100)
    code[:7] = b'\x8b\x04\x8d' + bytes(4)
    with open(src, 'wb') as f:
        f.write(le_fixture(bytes(code), fixups=((3, 0xFFFC0000, 7),)))
    try:
        plant_le_call(src, dst, 'VXD!7EAD.0123')
        with open(dst, 'rb') as f:
            return le_services(f.read())[0] == ['VXD!7EAD.0123']
    except Refused:
        return False


# ---- NE: the imports of a 16-bit Windows module

# the source types of an NE relocation record and the bytes each writes: 0 the low
# byte, 2 a selector, 3 a far pointer, 5 an offset, 11 a 48-bit pointer, 13 a 32-bit
# offset
NE_SRC_SIZE = {0: 1, 2: 2, 3: 4, 5: 2, 11: 6, 13: 4}


def ne_sources(b, start, size, first, width, chained, where):
    """Checks the places one relocation record writes in its segment's data, which is
    size bytes at file offset start. The record's offset (the word at its offset 2) is
    the first place. A record without the additive flag (flags bit 2) is a chain: the
    word at each place is the offset of the next, 0xFFFF ending it. Each place, with
    the bytes the source type writes and the chain's word, must lie inside the
    segment's data, and a chain must not come back to a place it has been."""
    need = max(width, 2) if chained else width
    seen = set()
    at = first
    while True:
        if at + need > size:
            raise Refused('%s %s offset 0x%X, outside its segment of %d bytes'
                          % (where, 'writes at' if not seen else 'has its chain go on to', at, size))
        if not chained:
            return
        if at in seen:
            raise Refused('%s: its chain comes back to offset 0x%X' % (where, at))
        seen.add(at)
        at = u16(b, start + at)
        if at == 0xFFFF:
            return


def ne_imports(b):
    ne = u32(b, 0x3C)

    def w(o):
        return u16(b, ne + o)
    nseg, nmod = w(0x1C), w(0x1E)
    segtab, modref, impnames = ne + w(0x22), ne + w(0x28), ne + w(0x2A)
    shift = w(0x32)
    if nseg == 0 or shift > 16:
        raise Refused('%d segments, alignment shift %d' % (nseg, shift))

    def pstr(o):
        n = u8(b, o)
        if o + 1 + n > len(b):
            raise Refused('a name runs past the end of the file')
        return bytes(b[o + 1:o + 1 + n]).decode('ascii', 'replace')
    mods = [pstr(impnames + u16(b, modref + 2 * i)) for i in range(nmod)]
    imports, notes = [], []
    for s in range(nseg):
        e = segtab + 8 * s
        sector, length, flags = u16(b, e), u16(b, e + 2), u16(b, e + 4)
        if not flags & 0x0100:      # no relocations
            continue
        if sector == 0:
            raise Refused('segment %d has relocations and no data' % (s + 1))
        start = sector << shift
        size = length or 0x10000
        rel = start + size
        n = u16(b, rel)
        if rel + 2 + 8 * n > len(b):
            raise Refused('segment %d\'s relocations run past the end of the file' % (s + 1))
        for r in range(n):
            o = rel + 2 + 8 * r
            src, flg = u8(b, o), u8(b, o + 1)
            if src not in NE_SRC_SIZE or flg & 0xF8:
                raise Refused('segment %d relocation %d: source type %d, flags 0x%02X'
                              % (s + 1, r, src, flg))
            ne_sources(b, start, size, u16(b, o + 2), NE_SRC_SIZE[src], not flg & 0x04,
                       'segment %d relocation %d' % (s + 1, r))
            kind = flg & 3
            if kind in (1, 2):
                m = u16(b, o + 4)
                if not 1 <= m <= nmod:
                    raise Refused('segment %d relocation %d: module %d of %d' % (s + 1, r, m, nmod))
                if kind == 1:
                    imports.append('%s!#%d' % (mods[m - 1], u16(b, o + 6)))
                else:
                    imports.append('%s!%s' % (mods[m - 1], pstr(impnames + u16(b, o + 6))))
    return imports, notes


def ne_has_export(b, name):
    ne = u32(b, 0x3C)
    resident = ne + u16(b, ne + 0x26)
    modref = ne + u16(b, ne + 0x28)
    nonresident = u32(b, ne + 0x2C)
    nonresident_size = u16(b, ne + 0x20)
    name = name.upper()
    found = False

    def names(start, end, table):
        if not ne + 0x40 <= start < end <= len(b):
            raise Refused('invalid NE %s name table bounds' % table)
        pos = start
        while pos < end:
            size = u8(b, pos)
            if not size:
                return
            ordinal = pos + 1 + size
            if ordinal + 2 > end:
                raise Refused('truncated NE %s name table entry' % table)
            yield b[pos + 1:ordinal], u16(b, ordinal)
            pos = ordinal + 2
        raise Refused('unterminated NE %s name table' % table)

    for entry, ordinal in names(resident, modref, 'resident'):
        if ordinal and entry.upper() == name:
            found = True
    if nonresident_size:
        for entry, ordinal in names(nonresident, nonresident + nonresident_size, 'non-resident'):
            if ordinal and entry.upper() == name:
                found = True
    return found


def map_path(path, maps=None):
    """The linker's map of an image, X.map for X.386, in the folder maps or beside it."""
    mapped = os.path.splitext(str(path))[0] + '.map'
    return os.path.join(maps, os.path.basename(mapped).lower()) if maps else mapped


def read_image(path, check_group_callback=False, maps=None, scan=None, any_map=False):
    """(kind, what the image uses, notes). scan is le_services()'s. maps is the folder
    of the link maps, which name where an image's package ID stands."""
    b = open(path, 'rb').read()
    k = kind_of(b)
    if k == 'LE':
        calls, notes = le_services(b, scan, map_span(path, maps, any_map), map_starts(path, maps, any_map))
        return 'x86', calls, notes
    if k == 'NE':
        imps, notes = ne_imports(b)
        if check_group_callback and not ne_has_export(b, b'GRPWNDPROC'):
            raise Refused('GrpWndProc must be exported for Windows 3.0 DDE replies')
        return 'win16', imps, notes
    raise Refused(k)


# ---- the lists

def key(entry):
    mod, sym = entry.split('!', 1)
    return (mod.upper(), sym)


def scan_row(f, where):
    """The proof bytes of a SCAN row, KEY FLAVOURS SCAN UNIT HEX REASON, from its
    fields. The bytes must hold one CD 20 whose dword is the row's service, and more
    than the six bytes of a call."""
    rest = f[2].split(None, 3)
    if len(rest) != 4 or rest[0] != 'SCAN' or not re.fullmatch('(?:[0-9A-F]{2}){7,}', rest[2]):
        raise Refused('%s: not SCAN UNIT PROOF-BYTES-IN-HEX REASON, with seven bytes or more' % where)
    proof = bytes.fromhex(rest[2])
    at = proof.find(b'\xCD\x20')
    if at < 0 or proof.find(b'\xCD\x20', at + 1) >= 0 or at + 6 > len(proof):
        raise Refused('%s: the proof bytes hold one CD 20 and its dword' % where)
    svc, dev = struct.unpack_from('<HH', proof, at + 2)
    if f[0].split('!')[1] != '%04X.%04X' % (dev, svc & 0x7FFF):
        raise Refused('%s: the proof bytes are of another service than %s' % (where, f[0]))
    return proof


def read_list(path, flavour):
    """The imports and service calls the list allows; a SCAN row allows none."""
    return parse_list(path, flavour)[0]


def parse_list(path, flavour):
    """(what the list allows, {key: proof bytes} of its SCAN rows)."""
    allowed, scan = set(), {}
    seen = {}
    raw = open(path, 'rb').read()
    try:
        text = raw.decode('ascii')
    except UnicodeDecodeError:
        raise Refused('%s is not ASCII' % path)
    for n, line in enumerate(text.splitlines(), 1):
        t = line.strip()
        if not t or t.startswith('#'):
            continue
        f = t.split(None, 2)
        if len(f) < 2 or f[0].count('!') != 1 or not all(f[0].split('!')):
            raise Refused('%s line %d: not MODULE!SYMBOL FLAVOURS [notes]' % (path, n))
        fl = f[1].split(',')
        if not all(x and x == x.lower() and x.replace('-', '').isalnum() for x in fl):
            raise Refused('%s line %d: flavours %r' % (path, n, f[1]))
        mod, sym = f[0].split('!')
        if mod.upper() == 'VXD':
            ok = (len(sym) == 9 and sym[4] == '.' and all(c in '0123456789ABCDEF' for c in sym[:4] + sym[5:])
                  and int(sym[5:], 16) < 0x8000)
            if not ok:
                raise Refused('%s line %d: a service is VXD!DDDD.SSSS in upper-case hex, below 8000' % (path, n))
        if sym.startswith('#') and not sym[1:].isdigit():
            raise Refused('%s line %d: an ordinal is #n in decimal' % (path, n))
        k = key(f[0])
        if k in seen:
            raise Refused('%s line %d: the row of line %d again' % (path, n, seen[k]))
        seen[k] = n
        proof = None
        word = f[2].split()[0] if len(f) > 2 else ''
        # SCAN with punctuation on it is a SCAN row miswritten, not a note that allows
        if mod.upper() == 'VXD' and (word.upper() == 'SCAN' or (word.startswith('SCAN') and not word[4].isalpha())):
            proof = scan_row(f, '%s line %d' % (path, n))
        if 'all' in fl or flavour in fl:
            if proof is None:
                allowed.add(k)
            else:
                scan[k] = proof
    return allowed, scan


def list_path(lists, binary, kind):
    return os.path.join(lists, '%s-%s.allow' % (os.path.basename(binary).lower(), kind))


def shown_path(p):
    """p as shown in a message: relative to the working folder, or as it is when there
    is none (os.path.relpath raises ValueError across drives on Windows)."""
    try:
        return os.path.relpath(p)
    except ValueError:
        return p


def check(binaries, lists, flavour, quiet=False, maps=None):
    """Returns the failures, each a line."""
    fails = []
    for path in binaries:
        name = os.path.basename(path)
        try:
            kind = 'x86' if kind_of(open(path, 'rb').read()) == 'LE' else 'win16'
            lp = list_path(lists, path, kind)
            scan, listed = {}, os.path.isfile(lp)
            if listed:
                allowed, scan = parse_list(lp, flavour)
            kind, used, notes = read_image(path, name.lower() == 'rdcugrp.exe', maps, scan)
            if not listed:
                raise Refused('no list (%s)' % shown_path(lp))
        except (Refused, OSError) as e:
            fails.append('%s: refused: %s' % (name, e))
            continue
        if not quiet:
            for note in notes:
                if 'near call' in note:
                    print('%s: %s' % (name, note))
        bad = sorted({u for u in used if key(u) not in allowed})
        for u in bad:
            fails.append('%s: %s is not in %s (%d use%s)' % (name, u, os.path.basename(lp),
                         used.count(u), '' if used.count(u) == 1 else 's'))
            if kind == 'x86':
                fails.extend('%s:   %s' % (name, line) for line in describe_hits(path, {key(u)}, maps))
        if not quiet:
            unused = len(allowed - {key(u) for u in used})
            print('%-14s %-6s %3d distinct %s, %s%s' % (
                name, kind, len({key(u) for u in used}), 'service calls' if kind == 'x86' else 'imports',
                'within its list' if not bad else '%d not in its list' % len(bad),
                '; %d row(s) of the list not used' % unused if unused else ''))
    return fails


def report(binaries, maps=None):
    rc = 0
    for path in binaries:
        try:
            kind, used, notes = read_image(path, maps=maps)
        except (Refused, OSError) as e:
            print('%s: refused: %s' % (path, e))
            rc = 1
            continue
        print('%s (%s): %d distinct' % (path, kind, len(set(used))))
        for u in sorted(set(used)):
            print('  %-24s %d' % (u, used.count(u)))
        for n in notes:
            print('  note: %s' % n)
    return rc


# ---- the self-tests: faults planted into copies, each to be refused

def plant_le_call(src, dst, call):
    """Copy src to dst with the six bytes of a service call written where no fixup
    writes and no CD 20 is, in the file's bytes of object 1."""
    b = bytearray(open(src, 'rb').read())
    le = u32(b, 0x3C)
    pagesize, npages, lastpage = u32(b, le + 0x28), u32(b, le + 0x14), u32(b, le + 0x2C)
    objtab, pagemap = le + u32(b, le + 0x40), le + u32(b, le + 0x48)
    fixpages, fixrecs, datapages = le + u32(b, le + 0x68), le + u32(b, le + 0x6C), u32(b, le + 0x80)
    nobj = u32(b, le + 0x44)
    objsize = [0] + [u32(b, objtab + 24 * i) for i in range(nobj)]
    first, count = u32(b, objtab + 12), u32(b, objtab + 16)
    dev, svc = call.split('!')[1].split('.')
    payload = b'\xCD\x20' + struct.pack('<HH', int(svc, 16), int(dev, 16))
    # object 1's bytes, a page of zeros before them: le_fixups reads an operand's own
    # bytes, which may start on the page before
    img = bytearray((count + 2) * pagesize)
    for k in range(count):
        e = pagemap + 4 * (first + k - 1)
        num = (b[e] << 16) | (b[e + 1] << 8) | b[e + 2]
        if b[e + 3] == 0:
            at = datapages + (num - 1) * pagesize
            data = b[at:at + (lastpage if num == npages else pagesize)]
            img[(k + 1) * pagesize:(k + 1) * pagesize + len(data)] = data
    for k in range(count):
        page = first + k
        e = pagemap + 4 * (page - 1)
        num = (b[e] << 16) | (b[e + 1] << 8) | b[e + 2]
        if b[e + 3] != 0:
            continue
        n = lastpage if num == npages else pagesize
        fx = bytearray(pagesize)
        fp0, fp1 = u32(b, fixpages + 4 * (page - 1)), u32(b, fixpages + 4 * page)
        for pos, size in le_fixups(b, fixrecs + fp0, fixrecs + fp1, objsize, nobj, pagesize, 1, 2 + count,
                                   code=img[k * pagesize:(k + 3) * pagesize]):
            pos -= pagesize
            for j in range(max(pos, 0), min(pos + size, pagesize)):
                fx[j] = 1
        base = datapages + (num - 1) * pagesize
        for i in range(8, n - 16):
            if not any(fx[i - 6:i + 12]) and b'\xCD' not in b[base + i - 6:base + i + 12]:
                b[base + i:base + i + 6] = payload
                open(dst, 'wb').write(b)
                return
    raise Refused('no place to plant a call in %s' % src)


def plant_ne(src, dst, how, avoid=frozenset()):
    """Copy src to dst with its first import by ordinal changed: 'ordinal' to ordinal
    4095 of the same module, 'module' to the same ordinal of another module (the first
    import for which that is not a row of avoid, the binary's list, as a module's
    ordinal may be another module's import too), 'offset' to write at offset 0xFFFE,
    outside its segment; or with the first chained record's chain changed: 'loop' to
    come back to its first place, 'link' to go on to offset 0xFFFE. 'offset' and 'link'
    take a segment shorter than 0xFFFE bytes."""
    b = bytearray(open(src, 'rb').read())
    ne = u32(b, 0x3C)
    nseg, nmod = u16(b, ne + 0x1C), u16(b, ne + 0x1E)
    segtab, shift = ne + u16(b, ne + 0x22), u16(b, ne + 0x32)
    modref, impnames = ne + u16(b, ne + 0x28), ne + u16(b, ne + 0x2A)

    def modname(i):
        o = impnames + u16(b, modref + 2 * (i - 1))
        return bytes(b[o + 1:o + 1 + u8(b, o)]).decode('ascii', 'replace')
    for s in range(nseg):
        e = segtab + 8 * s
        sector, length, flags = u16(b, e), u16(b, e + 2), u16(b, e + 4)
        if not flags & 0x0100:
            continue
        start, size = sector << shift, length or 0x10000
        if size >= 0xFFFE and how in ('offset', 'link'):
            continue                # 0xFFFE would lie inside it
        far = 0xFFFE
        rel = start + size
        for r in range(u16(b, rel)):
            o = rel + 2 + 8 * r
            if how in ('loop', 'link'):
                if b[o + 1] & 0x04:
                    continue
                at = u16(b, o + 2)
                struct.pack_into('<H', b, start + at, at if how == 'loop' else far)
            elif b[o + 1] & 3 != 1:
                continue
            elif how == 'ordinal':
                struct.pack_into('<H', b, o + 6, 4095)
            elif how == 'offset':
                struct.pack_into('<H', b, o + 2, far)
            else:
                m = u16(b, o + 4)
                if nmod < 2:
                    continue
                if key('%s!#%d' % (modname(m % nmod + 1), u16(b, o + 6))) in avoid:
                    continue
                struct.pack_into('<H', b, o + 4, m % nmod + 1)
            open(dst, 'wb').write(b)
            return
    raise Refused('no relocation record to change in %s' % src)


def ne_export_fixture(resident, nonresident):
    """An NE image with one segment, no relocations and the supplied name tables."""
    ne = 0x40
    b = bytearray(0x88)
    b[:2], b[ne:ne + 2] = b'MZ', b'NE'
    struct.pack_into('<I', b, 0x3C, ne)
    struct.pack_into('<H', b, ne + 0x1C, 1)  # one segment
    struct.pack_into('<HH', b, ne + 0x20, len(nonresident), 0x40)
    start = len(b) - ne
    end = start + len(resident)
    struct.pack_into('<HHHI', b, ne + 0x26, start, end, end, ne + end)
    return b + resident + nonresident


def self_test(binaries, lists, work, maps=None):
    """Each case must come out as stated; returns the number that did not."""
    if os.path.isdir(work):
        shutil.rmtree(work)
    os.makedirs(work)
    wl = os.path.join(work, 'lists')
    os.makedirs(wl)
    bad = 0

    def expect(what, paths, listdir, want_fail, needle=None):
        nonlocal bad
        f = check(paths, listdir, 'release', quiet=True, maps=maps)
        ok = bool(f) == want_fail and (needle is None or any(needle in x for x in f))
        print('%s  %s%s' % ('PASS' if ok else 'FAIL', what,
                            '' if not f else ' (%s)' % f[0]))
        if not ok:
            bad += 1

    les = [p for p in binaries if kind_of(open(p, 'rb').read()) == 'LE']
    nes = [p for p in binaries if kind_of(open(p, 'rb').read()) == 'NE']
    for p in binaries:
        for kind in ('x86', 'win16'):
            lp = list_path(lists, p, kind)
            if os.path.isfile(lp):
                shutil.copy(lp, wl)
    expect('every binary as built is within its list', binaries, lists, False)
    for src in les:
        dst = os.path.join(work, os.path.basename(src))
        plant_le_call(src, dst, 'VXD!7EAD.0123')
        expect('a service call planted in %s is refused' % os.path.basename(src), [dst], wl, True,
               'VXD!7EAD.0123')
    if les:
        src = les[0]
        dst = os.path.join(work, os.path.basename(src))
        plant_le_call(src, dst, 'VXD!7EAD.8123')
        expect('the jump form of it is the same service, refused', [dst], wl, True, 'VXD!7EAD.0123')
        short = open(src, 'rb').read()[:0x300]
        open(dst, 'wb').write(short)
        expect('a truncated LE image is refused', [dst], wl, True, 'refused')
    if nes:
        src = nes[0]
        dst = os.path.join(work, os.path.basename(src))
        plant_ne(src, dst, 'ordinal')
        expect('an import by an ordinal not listed, planted in %s, is refused' % os.path.basename(src),
               [dst], wl, True, '#4095')
        try:
            pick = next(p for p in nes if u16(open(p, 'rb').read(), u32(open(p, 'rb').read(), 0x3C) + 0x1E) > 1)
            dst2 = os.path.join(work, os.path.basename(pick))
            plant_ne(pick, dst2, 'module', read_list(list_path(wl, pick, 'win16'), 'release'))
            expect('an import moved to another module in %s is refused' % os.path.basename(pick),
                   [dst2], wl, True, 'not in')
        except StopIteration:
            pass
    for src in nes:
        dst = os.path.join(work, os.path.basename(src))
        try:
            plant_ne(src, dst, 'offset')
        except Refused:
            continue                # no import by ordinal to move (WINDRVCI.DLL imports nothing)
        expect('an import written at offset 0xFFFE, outside its segment, in %s is refused'
               % os.path.basename(src), [dst], wl, True, 'outside its segment')
    if nes:
        src = nes[0]
        dst = os.path.join(work, os.path.basename(src))
        plant_ne(src, dst, 'loop')
        expect('a relocation chain that comes back on itself, in %s, is refused' % os.path.basename(src),
               [dst], wl, True, 'comes back')
        plant_ne(src, dst, 'link')
        expect('a relocation chain that goes on outside its segment, in %s, is refused'
               % os.path.basename(src), [dst], wl, True, 'outside its segment')
    one = (les + nes)[0]
    name = os.path.basename(one)
    kind = 'x86' if one in les else 'win16'
    lp = list_path(wl, one, kind)
    text = open(lp, 'rb').read()
    os.remove(lp)
    expect('a binary with no list is refused', [one], wl, True, 'no list')
    real = os.path.relpath

    def across_drives(*a):
        raise ValueError("path is on mount 'E:', start on mount 'D:'")
    os.path.relpath = across_drives         # the working folder on another drive than the list
    try:
        expect('a missing list is reported when the working folder is on another drive',
               [one], wl, True, 'no list (')
    finally:
        os.path.relpath = real
    rows = [ln for ln in text.split(b'\r\n') if ln.strip() and not ln.startswith(b'#')]
    if rows:
        open(lp, 'wb').write(text + rows[0] + b'\r\n')
        expect('a list with a row twice is refused', [one], wl, True, 'again')
    open(lp, 'wb').write(text + b'KERNEL   all   no symbol\r\n')
    expect('a list with a malformed row is refused', [one], wl, True, 'MODULE!SYMBOL')
    if kind == 'x86':
        open(lp, 'wb').write(text + b'VXD!0001.00ab   all   lower-case hex\r\n')
        expect('a service row in lower-case hex is refused', [one], wl, True, 'upper-case')
    open(lp, 'wb').write(text)
    dosimg = os.path.join(work, 'DOSPROG.EXE')
    open(dosimg, 'wb').write(b'MZ' + b'\0' * 0x3E)
    open(os.path.join(wl, 'dosprog.exe-x86.allow'), 'wb').write(b'# empty\r\n')
    expect('an image of a format not read (a DOS program) is refused', [dosimg], wl, True, 'refused')
    group = os.path.join(work, 'group', 'RDCUGRP.EXE')
    os.makedirs(os.path.dirname(group))
    open(list_path(wl, group, 'win16'), 'wb').write(b'# empty\r\n')
    exported = b'\x0aGrpWndProc\x01\x00\x00'
    empty = b'\x00'
    for where, resident, nonresident in (
            ('resident', exported, empty), ('non-resident', empty, exported)):
        image = ne_export_fixture(resident, nonresident)
        open(group, 'wb').write(image)
        expect('a mixed-case export in the NE %s table is accepted' % where, [group], wl, False)
        open(group, 'wb').write(ne_export_fixture(resident[:-2] if where == 'resident' else resident,
                                                nonresident[:-2] if where == 'non-resident' else nonresident))
        expect('a truncated NE %s name is refused' % where, [group], wl, True,
               'truncated NE %s name table entry' % where)
        open(group, 'wb').write(image[:-1])
        expect('an NE image truncated after an export is refused', [group], wl, True, 'bounds')
    open(group, 'wb').write(ne_export_fixture(exported[:-3] + b'\0\0\0', empty))
    expect('an NE name with ordinal zero is not an export', [group], wl, True, 'must be exported')
    open(group, 'wb').write(ne_export_fixture(empty, empty))
    expect('an NE image without the callback export is refused', [group], wl, True, 'must be exported')
    # SCAN rows (le_services()), on images made here
    hit = bytes.fromhex('E8 CD 20 00 00 89 F0')
    row = {('VXD', 'F089.0000'): hit}
    # the object holds all but the row's last byte; the zero after it is padding
    full = bytes.fromhex('E8 CD 20 00 00 89 00')
    ends = le_fixture(b'\x90' + full[:-1])
    # one object of two pages that stand in the file in the other order, the match across
    # them, and its bytes once in the file, somewhere else
    apart = bytearray(le_fixture(hit[3:], bytes(0xFFD) + hit[:3]))
    struct.pack_into('<I', apart, 0x40 + 0xB0, 0x1000 + len(hit[3:]))
    struct.pack_into('<I', apart, 0x40 + 0xB0 + 16, 2)
    struct.pack_into('<I', apart, 0x40 + 0xB0 + 24 + 16, 0)
    apart[0x40 + 0xB0 + 48 + 2], apart[0x40 + 0xB0 + 48 + 6] = 2, 1
    apart = bytes(apart) + hit
    # as apart, with the one copy starting at the match's own CD 20 in the file, and the
    # object's second page taken from another one with the same bytes
    shared = bytearray(le_fixture(bytes(0xFFD) + hit[:3], hit[3:], hit[3:]))
    struct.pack_into('<I', shared, 0x40 + 0xB0, 0x1000 + len(hit[3:]))
    struct.pack_into('<I', shared, 0x40 + 0xB0 + 16, 2)
    struct.pack_into('<II', shared, 0x40 + 0xB0 + 24 + 12, 3, 1)
    struct.pack_into('<I', shared, 0x40 + 0xB0 + 48 + 16, 0)
    shared[0x40 + 0xB0 + 72 + 6], shared[0x40 + 0xB0 + 72 + 10] = 3, 2
    shared = bytes(shared)
    # the last page holds all but the match's last byte, a zero; the object goes on over
    # zeros, and the file has the whole match once, in the bytes after that page
    short = bytearray(le_fixture(b'\x90' + full))
    struct.pack_into('<I', short, 0x40 + 0x2C, len(full))
    short = bytes(short)
    padded = bytearray(le_fixture(b'\x90\x90'))
    padded[-0x800:-0x7FE] = b'\xCD\x20'
    padded = bytes(padded)
    # the package ID at offset 16: a CD 20 as its first and last two bytes, across each
    # of its ends, and just after it
    ident = (1, 16)

    def placed(at):
        return le_fixture(b'\x90' * at + b'\xCD\x20' + b'\x90' * 8)
    identified, last, before, across, after = (placed(at) for at in (16, 46, 15, 47, 48))

    def mapped_span(own, other):
        image = os.path.join(work, 'identity.386')
        with open(image, 'wb') as f:
            f.write(identified)
        with open(map_path(image), 'w', encoding='ascii') as f:
            f.write(MAP_IMAGE_LINE + hashlib.sha256(identified if own else other).hexdigest()
                    + '\n0001:00000010+      _rdcu_vxd_package\n')
        return [map_span(image), map_span(image, any_map=True)]
    # CD 20 FF FF as a backward near call's displacement: from E000h to E000h + 4 - DF33h
    wide, at, goes = 0x10000, 0xE000, 0xE000 + 4 - 0xDF33

    def far_on(before, operand):
        return le_fixture(bytes(at - len(before)) + before + operand + bytes(16), page=wide)
    near, jump = far_on(b'\xE8', b'\xCD\x20\xFF\xFF'), far_on(b'\xE9', b'\xCD\x20\xFF\xFF')
    after_other = far_on(b'\x90', b'\xCD\x20\xFF\xFF')
    to = {(1, goes): '_to_'}
    short_of, elsewhere = {(1, goes - 1): '_to_', (1, goes + 1): '_past_'}, {(2, goes): '_to_'}
    # mov al,0E8h and a real call of VTD's service 0, a symbol where its bytes would lead
    real = le_fixture(b'\xB0\xE8\xCD\x20\x00\x00\x05\x00' + bytes(0x2100), page=wide)
    at_real = {(1, 2 + 4 + 0x20CD): '_at_'}
    for what, cond in (
            ('a documented match is left out', le_services(le_fixture(b'\x90' + hit), row)[0] == []),
            ('with no row it is a call', le_services(le_fixture(b'\x90' + hit))[0] == ['VXD!F089.0000']),
            ('a row whose key is hit twice holds nowhere',
             len(le_services(le_fixture(hit, hit[1:]), row)[0]) == 2),
            ('a row whose bytes the file holds twice does not hold',
             len(le_services(le_fixture(b'\x90' + hit) + hit, row)[0]) == 1),
            ('a changed proof byte is a call', len(le_services(le_fixture(hit[:-1] + b'\xF1'), row)[0]) == 1),
            ('a fixup over the dword leaves the hit a call',
             le_services(le_fixture(b'\x90' + hit, fixups=(4,)))[0] == ['VXD!F089.0000+fixup']),
            ('a CD 20 the object ends in is a hit',
             le_services(le_fixture(bytes(0xFFE) + b'\xCD\x20'))[0] == ['VXD!0000.0000+cut']),
            ('and so is one the object ends in before its page does',
             le_services(le_fixture(b'\xCD\x20\x00\x00\x01'))[0] == ['VXD!0001.0000+cut']),
            ('a row does not take its last byte from the padding',
             le_services(ends, {('VXD', '0089.0000'): full})[0] == ['VXD!0089.0000+cut']),
            ('the same row holds where the object has the byte',
             le_services(le_fixture(b'\x90' + full), {('VXD', '0089.0000'): full})[0] == []),
            ('bytes elsewhere in the file do not stand for the match', le_services(apart, row)[0] == ['VXD!F089.0000']),
            ('nor does a copy that the match shares only its start with',
             shared.count(hit) == 1 and le_services(shared, row)[0] == ['VXD!F089.0000']),
            ('nor do zeros past what the file holds of the last page',
             le_services(short, {('VXD', '0089.0000'): full})[0] == ['VXD!0089.0000']),
            ('a CD 20 in the padding alone is none', le_services(padded)[0] == []),
            ('a fixup over CD 20 leaves no call', le_services(le_fixture(b'\x90' + hit, fixups=(2,)))[0] == []),
            # a target below its object: only the table of an indexed operand,
            # mov eax,[ecx*4+table]
            ('a table base below its object is taken for an indexed operand',
             not below_refused(b'\x8b\x04\x8d')),
            ('an offset below its object with no index is refused',
             below_refused(b'\x8b\x05') and below_refused(b'\x8b\x04\x25') and below_refused(b'\xb8')),
            ('nor is one with a base register', below_refused(b'\x8b\x84\x8d')),
            ('nor one more than 1 MB below', below_refused(b'\x8b\x04\x8d', 0xFFEFFFFF)
             and below_refused(b'\x8b\x04\x8d', 0x80000000)),
            ('nor a self-relative field below its object', below_refused(b'\x8b\x04\x8d', source=8)),
            ('an offset past its object is refused as before', below_refused(b'\x8b\x04\x8d', 0x2000)),
            ('a call is planted into an image with such a table base', below_planted(work)),
            ('a CD 20 in the package ID is none',
             le_services(identified, span=ident)[0] == [] and le_services(last, span=ident)[0] == []),
            ('without the map it is a call', len(le_services(identified)[0]) == 1),
            ('one byte before the package ID it is a call', len(le_services(before, span=ident)[0]) == 1),
            ('one byte past the package ID it is a call',
             len(le_services(across, span=ident)[0]) == 1 and len(le_services(after, span=ident)[0]) == 1),
            ('the same offset of another object is a call', len(le_services(identified, span=(2, 16))[0]) == 1),
            ('the map names the package ID',
             package_span('0002:00000010+      _rdcu_vxd_package\n') == (2, 16)
             and package_span('0002:00000010+      _rdcu_vxd_packages\n') is None),
            ('a map of other bytes names no package ID, but for the release check',
             mapped_span(False, b'other') == [None, (1, 16)] and mapped_span(True, b'') == [(1, 16), (1, 16)]),
            ('a near call whose displacement reads CD 20 is no call', le_services(near, starts=to)[0] == []
             and 'near call to _to_, not a call' in le_services(near, starts=to)[1][-1]),
            ('and so is a near jump', le_services(jump, starts=to)[0] == []),
            ('with no map it is a call', len(le_services(near)[0]) == 1),
            ('where no symbol starts at its target it is a call', len(le_services(near, starts=short_of)[0]) == 1),
            ('a symbol of another object does not do', len(le_services(near, starts=elsewhere)[0]) == 1),
            ('after another byte it is a call', len(le_services(after_other, starts=to)[0]) == 1),
            ('a dword the object ends in is a call still',
             le_services(le_fixture(bytes(at - 1) + b'\xE8\xCD\x20\xFF\xFF', page=wide), starts=to)[0]
             == ['VXD!0000.7FFF+cut']),
            ('a real service call after a byte E8 is a call, though a symbol stands where its bytes lead',
             le_services(real, starts=at_real)[0] == ['VXD!0005.0000']),
            ('a map names its image and no other',
             map_matches(MAP_IMAGE_LINE + hashlib.sha256(b'a').hexdigest(), b'a')
             and not map_matches(MAP_IMAGE_LINE + hashlib.sha256(b'a').hexdigest(), b'b')
             and not map_matches('', b'a'))):
        print('%s  %s' % ('PASS' if cond else 'FAIL', what))
        bad += not cond
    print('import check self-tests: %d case(s) not as expected' % bad)
    return bad


def main(argv):
    lists = os.path.join(HERE, 'imports')
    flavour = 'release'
    work = maps = None
    mode = 'check'
    paths = []
    i = 1
    while i < len(argv):
        a = argv[i]
        if a == '--lists':
            lists = argv[i + 1]
            i += 1
        elif a == '--flavour':
            flavour = argv[i + 1]
            i += 1
        elif a == '--maps':
            maps = argv[i + 1]
            i += 1
        elif a == '--work':
            work = argv[i + 1]
            i += 1
        elif a in ('--report', '--self-test'):
            mode = a[2:]
        elif a.startswith('-'):
            print(__doc__)
            return 2
        else:
            paths.append(a)
        i += 1
    if not paths:
        print(__doc__)
        return 2
    if mode == 'report':
        return report(paths, maps)
    if mode == 'self-test':
        if not work:
            print('--self-test needs --work DIR, a folder it may empty')
            return 2
        return 1 if self_test(paths, lists, work, maps) else 0
    fails = check(paths, lists, flavour, maps=maps)
    for f in fails:
        print('FAIL ' + f)
    print('import check: %d binaries, %d failure(s)' % (len(paths), len(fails)))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
