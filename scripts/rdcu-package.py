"""Write the common DOS and Win386 hand-over package ID for the src build."""

import argparse
import hashlib
import os
import re
import runpy
import struct
import subprocess
import tarfile
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parent.parent


def package_files(transfer_test=False):
    # Paths and per-file digests delimit the manifest. Normalize repository
    # text so checkouts with either line ending produce the same package.
    # This includes RDCUSERP and its shared request code under src/dostools.
    paths = {path for path in (ROOT / "src").rglob("*")
             if path.is_file() and path.suffix in (".asm", ".inc", ".c", ".h", ".commit", ".rc")}
    paths.update(ROOT / name for name in (
        "scripts/build.ps1", "scripts/build.sh", "scripts/build-win386.py", "scripts/build-builtin.py",
        "scripts/rdcu-package.py", "candidate/winusb/buildtools/fixvxd.py",
        # what else makes a shipped file's bytes
        "src/installer/OEMSETUP.INF", "scripts/gen-memfig.py", "scripts/mkcur.py", "scripts/bin2h.py",
        "scripts/bootcrc.py", "scripts/selfreloc.py", "scripts/mkstub.py", "scripts/mkico.py",
    ))
    paths.add(ROOT / "scripts/rdcucore.txt")
    manifest = hashlib.sha256(b"RDCU DOS and Win386 src package v3\n")
    for path in sorted(paths, key=lambda item: item.as_posix()):
        name = path.relative_to(ROOT).as_posix()
        digest = hashlib.sha256(path.read_bytes().replace(b"\r\n", b"\n"))
        manifest.update(f"{name} {digest.hexdigest()}\n".encode("ascii"))

    # The shipped 0.13 build is the default. Explicit 0 selects the 0.8 comparison image.
    api_v09 = os.environ.get("RDCU_API_V09") or "1"
    if api_v09 not in ("0", "1"):
        raise SystemExit("RDCU_API_V09 must be 0 or 1.")
    if api_v09 == "1":
        manifest.update(b"RDCU_API_V09=1\n")

    pins = read_pin(ROOT / 'src/dos/core.commit') + read_pin(ROOT / 'src/dos/class.commit')
    values = byte_list(bytes.fromhex(pins))
    files = {'rdcupin.inc': f'%define RDCU_PIN_BYTES {values}\r\n'}
    normal = manifest.copy()
    normal.update(b'normal\n')
    offer = manifest.copy()
    offer.update(b'transfer-test\n' if transfer_test else b'normal\n')
    test = manifest.copy()
    test.update(b'init-failure\n')
    values = byte_list(offer.digest())
    files['rdcupkg.h'] = f'#define RDCU_PACKAGE_BYTES {values}\r\n'
    files['rdcupkg.inc'] = (f'%define RDCU_PACKAGE_BYTES {values}\r\n'
                           f'%define RDCU_IMAGE_PACKAGE_BYTES {byte_list(normal.digest())}\r\n')
    files['rdcupktf.inc'] = ('%undef RDCU_PACKAGE_BYTES\r\n'
                            f'%define RDCU_PACKAGE_BYTES {byte_list(test.digest())}\r\n')
    return {name: content.encode('ascii') for name, content in files.items()}


# The resident offsets the VxD finds the delivered startup declaration by (record
# 0010, section 21.6). The generator is this script and its inputs are the DOS shell
# sources under src, so the package ID covers both. NAME is the RDCU_LOC_ constant,
# the symbol is the shell's label.
LOCATOR_SYMBOLS = (
    ('OFFER', 'ho_block'), ('SIS', 'ho_sis'), ('PATH', 'ho_path'), ('ACTIVE', 'ho_active'),
    ('ROUTE', 'ho_route'), ('RESIDENT_WORD', 'ho_res_bytes'), ('CB', 'cb'),
)
LOCATOR_FILE = 'rdcuholoc.h'
LOCATOR_MARK = 0x4C4F
TRANSFER_SHELL_FLAGS = ('-DRDCU_TEST_TRANSFER', '-DRDCU_TEST_PAD=0', '-DRDCU_WIN_TRACE')


def locator_values(nasm, contract, settings_count, directory, sources=None, symbols=LOCATOR_SYMBOLS,
                   transfer_test=False):
    """Assemble the DOS shell with a table of its symbols after it and read the table."""
    sources = Path(sources) if sources else ROOT / 'src/dos'
    # The child runs in another folder: resolve a NASM given by path, keep a bare name to the PATH.
    if Path(nasm).is_file():
        nasm = Path(nasm).resolve()
    api_v09 = os.environ.get('RDCU_API_V09') or '1'
    if api_v09 not in ('0', '1'):
        raise SystemExit('RDCU_API_V09 must be 0 or 1.')
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        source = work / 'locate.asm'
        names = ', '.join(symbol for _, symbol in symbols)
        source.write_text(f'%include "rdcudos.asm"\nrdcu_locator: dw {LOCATOR_MARK}, {names}\n',
                          encoding='ascii')
        image = work / 'locate.bin'
        diagnostic = TRANSFER_SHELL_FLAGS if transfer_test else ()
        subprocess.run([str(nasm), '-f', 'bin', *diagnostic, f'-I{sources}/', f'-I{ROOT / "src/include"}/',
                        f'-I{Path(directory).resolve()}/', f'-DRDCU_CONTRACT=0x{contract:08X}',
                        f'-DRDHO_CORE_SETTING_COUNT={settings_count}', f'-DRDCU_API_V09={api_v09}', '-o', str(image), str(source)],
                       check=True, cwd=work, timeout=120)
        data = image.read_bytes()
    count = len(symbols) + 1
    table = struct.unpack_from('<' + 'H' * count, data, len(data) - 2 * count)
    if table[0] != LOCATOR_MARK:
        raise ValueError('the DOS shell symbol table is not at the end of the assembly')
    return {name: value for (name, _), value in zip(symbols, table[1:])}


def locator_header(values):
    lines = ['/* Written by scripts/rdcu-package.py from the assembled DOS shell: the offsets of its',
             '   startup declaration in the resident segment (design record 0010, section 21.6). */']
    lines += [f'#define RDCU_LOC_{name} 0x{values[name]:04X}u' for name, _ in LOCATOR_SYMBOLS]
    return ('\r\n'.join(lines) + '\r\n').encode('ascii')


def prepare_locator(directory, nasm, contract, settings_count, transfer_test=False):
    """Write the locator header from the DOS shell assembled with the package in directory."""
    content = locator_header(locator_values(nasm, contract, settings_count, directory,
                                            transfer_test=transfer_test))
    (Path(directory) / LOCATOR_FILE).write_bytes(content)
    return content


def stamped_offer(shell, layout):
    """The offset of the one stamped offer in the shell, or -1."""
    signature = b'RDHO' + struct.pack('<HH', layout['RDHO_SIZE'], layout['RDHO_VERSION'])
    return shell.find(signature) if shell.count(signature) == 1 else -1


def read_locator(directory):
    text = (Path(directory) / LOCATOR_FILE).read_text(encoding='ascii')
    found = dict(re.findall(r'^#define RDCU_LOC_(\w+) (0x[0-9A-F]{4})u\r?$', text, re.M))
    values = {name: int(found[name], 0) for name, _ in LOCATOR_SYMBOLS if name in found}
    if len(values) != len(LOCATOR_SYMBOLS) or len(found) != len(LOCATOR_SYMBOLS):
        raise ValueError(f'{LOCATOR_FILE}: unexpected locator constants')
    return values


def check_locator(shell, values, layout, stamped):
    """Hold the shell's bytes to the offsets the VxD will use to find its declaration.
    The offer's offset is the one of the stamped offer the identity check found."""
    if values['OFFER'] != stamped:
        raise ValueError('shell offer differs from the locator')
    spans = {'SIS': 18, 'PATH': 96, 'ACTIVE': 4, 'ROUTE': 2, 'OFFER': layout['RDHO_SIZE'],
             'CB': 212 + 2 * 64 * 16}   # the block layer's control block (rdcures.inc, CB_TOTAL)
    ordered = sorted((values[name], values[name] + size, name) for name, size in spans.items())
    for (_, end, first), (start, _, second) in zip(ordered, ordered[1:]):
        if end > start:
            raise ValueError(f'locator spans of {first} and {second} overlap')
    # The cutoff word follows the offer.
    if values['RESIDENT_WORD'] != values['OFFER'] + layout['RDHO_SIZE']:
        raise ValueError('shell resident word differs from the locator')
    # Every span ends inside the shell and before the word INIT's cutoff must clear.
    if (ordered[-1][1] > 0x10000 or len(shell) < values['RESIDENT_WORD'] + 2 or
            max(end for _, end, _ in ordered) > values['RESIDENT_WORD']):
        raise ValueError('locator span outside the resident shell')
    # Zero storage cannot be told from its neighbours by its bytes. The shell declares
    # the shared words in one run that ends at the SIS, whose bytes are checked below.
    if values['ROUTE'] != values['ACTIVE'] + 4 or values['SIS'] != values['ROUTE'] + 2:
        raise ValueError('shell shared words differ from the locator')
    if values['ACTIVE'] % 4:
        raise ValueError('locator ACTIVE is not four-byte aligned')
    sis = values['SIS']
    expected = (b'\x03\x00' + b'\0\0\0\0' + struct.pack('<HHHH', values['PATH'], 0, values['OFFER'], 0)
                + b'\0\0\0\0')
    if shell[sis:sis + 18] != expected:
        raise ValueError('shell SIS differs from the locator')
    # The INT 13h service reads the BIOS disks' heads and sectors at the block's bytes 54 and 55
    # (rdcui13.inc, i13geom: into EBX and ECX, by SI).
    for field, register in ((54, 0x9c), (55, 0x8c)):
        if bytes((0x2e, 0x66, 0x0f, 0xb6, register)) + struct.pack('<H', values['CB'] + field) not in shell:
            raise ValueError('shell control block differs from the locator')
    if shell[values['OFFER']:values['OFFER'] + 4] != b'RDHO':
        raise ValueError('shell offer differs from the locator')
    for name in ('PATH', 'ACTIVE', 'ROUTE'):
        start = values[name]
        if any(shell[start:start + spans[name]]) or len(shell) < start + spans[name]:
            raise ValueError(f'shell {name} storage is not clear or differs from the locator')


def read_layout(settings_count):
    if settings_count < 8:
        raise ValueError("The handover requires at least eight core settings")
    text = (ROOT / 'src/include/rdcuho.inc').read_text(encoding='ascii')
    layout = {name: int(re.search(rf'^{name}\s+equ\s+(\d+)\b', text, re.M)[1])
              for name in ('RDHO_VERSION',)}
    # The resident block is of one size (src/include/rdcuho.h). The rows are in the core.
    layout['RDHO_SIZE'] = 168
    return layout


def read_pin(path):
    try:
        source = path.read_text(encoding='ascii')
    except (OSError, UnicodeDecodeError) as error:
        raise SystemExit(f'{path}: cannot read pin file: {error}') from error
    lines = [line.strip() for line in source.splitlines()
             if line.strip() and not line.strip().startswith('#')]
    if len(lines) != 1 or not re.fullmatch('[0-9a-f]{40}', lines[0]):
        raise SystemExit(f'{path} holds no single 40-digit commit.')
    return lines[0]


def byte_list(data):
    return ', '.join(f'0x{byte:02x}' for byte in data)


def package_bytes(content):
    return bytes(int(value, 16) for value in re.findall(rb'0x([0-9a-f]{2})', content))


def prepare_package(directory, supplied=False, transfer_test=False):
    files = package_files(transfer_test)
    if not supplied:
        directory.mkdir(parents=True, exist_ok=True)
    for name, expected in files.items():
        path = directory / name
        if supplied:
            if not path.is_file() or path.read_bytes() != expected:
                raise ValueError(f'{path}: stale or invalid package file')
        else:
            path.write_bytes(expected)
    return files


# Shared scopes include the DOS-only controller and class sources.
PIN_PATHS = {
    'core': ('src/include', 'src/common', 'src/uhci', 'src/ohci', 'src/ehci',
             'src/xhci', 'src/usb4', 'hostlib/vxd', 'scripts/vxdh-services.py',
             'tests/host'),
    'class': ('src/include', 'src/common', 'src/basic/hid', 'src/basic/storage', 'src/basic/uas',
              'src/basic/cdrom', 'src/class/serial', 'src/manufacturer/serial',
              'src/class/audio', 'src/class/midi', 'src/class/video'),
}


def blob_id(data):
    return hashlib.sha1(f'blob {len(data)}\0'.encode('ascii') + data).hexdigest()


def matches_blob(data, digest):
    lf = data.replace(b"\r\n", b"\n")
    return digest in (blob_id(data), blob_id(lf), blob_id(lf.replace(b"\n", b"\r\n")))


def verify_inputs(tree, pin, paths, archive=None, objects=None):
    git = ['git', '--no-optional-locks', '-c', 'core.fsmonitor=false',
           '-C', str(objects or tree)]
    try:
        subprocess.check_output([*git, 'cat-file', '-e', pin + '^{commit}'], stderr=subprocess.DEVNULL, timeout=30)
    except subprocess.CalledProcessError as error:
        raise ValueError(f'{objects or tree}: wrong pin or missing object, expected {pin}') from error
    entries = subprocess.check_output(
        [*git, 'ls-tree', '-r', '-z', pin, '--', *paths], timeout=30)
    expected = {}
    for record in entries.decode('utf-8').split('\0')[:-1]:
        info, name = record.split('\t', 1)
        mode, kind, digest = info.split()
        if kind != 'blob' or mode not in ('100644', '100755'):
            raise ValueError(f'{name}: pinned input must be a regular file')
        expected[name] = digest

    actual = {}
    for name in paths:
        base = tree / name
        candidates = base.rglob('*') if base.is_dir() else [base]
        for unit in candidates:
            if unit.is_symlink():
                raise ValueError(f'{unit}: pinned input must be a regular file')
            if unit.is_file():
                actual[unit.relative_to(tree).as_posix()] = unit
    if actual.keys() != expected.keys():
        raise ValueError(f'{tree}: pinned input inventory differs: '
                         f'{sorted(actual.keys() ^ expected.keys())}')
    for name, unit in actual.items():
        if not matches_blob(unit.read_bytes(), expected[name]):
            raise ValueError(f'{tree}: modified pinned input {name}')

    if archive is not None:
        seen = set()
        with tarfile.open(archive) as source:
            for member in source:
                name = member.name
                if member.isdir() or not any(name == path or name.startswith(path + '/')
                                              for path in paths):
                    continue
                if (name in seen or not member.isfile() or name not in expected
                        or not matches_blob(source.extractfile(member).read(), expected[name])):
                    raise ValueError(f'{archive}: modified pinned archive input {name}')
                seen.add(name)
        if seen != expected.keys():
            raise ValueError(f'{archive}: pinned archive inventory differs')


def check_dos(directory, contract, settings_count, locator):
    files = package_files()
    pins = package_bytes(files['rdcupin.inc'])
    package = package_bytes(files['rdcupkg.h'])
    layout = read_layout(settings_count)
    contract = struct.pack('<I', contract)
    stamp = b'RDCU DOS identity\0'
    for folder, name, offer in (
        (directory, 'RDCUDOS.SYS', package),
        (directory / 'test', 'RDCUDOSF.SYS', package_bytes(files['rdcupktf.inc'])),
    ):
        shell = (folder / name).read_bytes()
        pos = shell.find(stamp)
        start = pos + len(stamp)
        offer_pos = stamped_offer(shell, layout)
        if folder == directory:
            # Only the normal shell is the one the VxD finds its declaration in.
            check_locator(shell, read_locator(locator), layout, offer_pos)
        if (pos < 0 or shell[start:start + 76] != contract + pins + package
                or shell.count(stamp) != 1 or offer_pos < 0
                or shell[offer_pos + 16:offer_pos + 52] != contract + offer):
            raise ValueError(f'{name}: DOS shell identity differs')
    for folder in (directory, directory / 'test'):
        image = folder / 'RDCUCORE.BIN'
        header = image.read_bytes()[:128]
        if header[:4] != b'RDCI' or header[44:48] != contract or header[56:] != pins + package:
            raise ValueError(f'{image}: DOS image identity differs')
    print('DOS shell and image identities checked (normal and diagnostic)')


# The admission gate of the enhanced-mode images (record 0010, section 20.9). Each
# image is closed until every reading its row names is ticked in the roadmap, and
# no row may drop one of the readings question 1127 waits for.
GATE_FILE = ROOT / 'scripts/enhgate.txt'
GATE_IMAGES = {'RDCUENH.386': 0x030A, 'RDCUW30.386': 0x0300}
GATE_SELECTORS = {'RDCUENH.386': b'WINVXD:31', 'RDCUW30.386': b'WINVXD:30'}
GATE_READINGS = ('7.2-R', '7.3-R', '7.4-R', '7.5-R', '7.6-R', '7.9-R')
# and those of one image alone: what only a Windows 3.0 guest can show (record 0010, section 22.7)
GATE_OWN_READINGS = {'RDCUW30.386': ('7.13-R',)}
SETUP_IMAGES = ('RDCUINS.EXE', 'RDCUUNI.EXE')
# Text only the DOS shell's diagnostic builds carry (RDCU_WIN_TRACE).
SHELL_TRACE = b'RDCUWIN: '
# The diagnostic builds spell their markers on the debug port E9h one immediate character
# at a time: a byte loaded into AL, then OUT 0E9h, or OUT DX with the port in EDX or DX,
# where the next character's OUT DX may reuse the port (record 0010, section 20.9). A signature, not a
# disassembly: the build holds it to the diagnostic images, which must match it, and to
# the normal images, which must not.
_E9_OUT = rb'(?:\xE6\xE9|\xBA\xE9\x00\x00\x00\xEE|\x66\xBA\xE9\x00\xEE)'
DIAGNOSTIC_MARKER = re.compile(rb'\xB0[\x20-\x7E]' + _E9_OUT + rb'\xB0[\x20-\x7E](?:\xEE|' + _E9_OUT + rb')',
                               re.S)


def read_gate(path=GATE_FILE):
    rows = {}
    for number, line in enumerate(Path(path).read_text(encoding='ascii').splitlines(), 1):
        fields = line.split()
        if not fields or fields[0].startswith('#'):
            continue
        where = f'{path}:{number}'
        if len(fields) < 4:
            raise ValueError(f'{where}: a gate row names an image, its VMM, its state and readings')
        name, vmm, state, *readings = fields
        if name not in GATE_IMAGES or name in rows:
            raise ValueError(f'{where}: unknown or repeated gate image {name}')
        if not re.fullmatch('[0-9A-F]{4}', vmm) or int(vmm, 16) != GATE_IMAGES[name]:
            raise ValueError(f'{where}: {name} targets VMM {GATE_IMAGES[name]:04X}h, not {vmm}')
        if state not in ('closed', 'open'):
            raise ValueError(f'{where}: gate state must be closed or open, not {state}')
        if len(set(readings)) != len(readings):
            raise ValueError(f'{where}: {name} names a reading twice')
        lacking = [task for task in GATE_READINGS + GATE_OWN_READINGS.get(name, ()) if task not in readings]
        if lacking:
            raise ValueError(f'{where}: {name} gate lacks reading {", ".join(lacking)}')
        rows[name] = (state, tuple(readings))
    if rows.keys() != GATE_IMAGES.keys():
        raise ValueError(f'{path}: gate rows {sorted(rows)} differ from {sorted(GATE_IMAGES)}')
    return rows


def check_gate(rows, roadmap):
    """The state of each image, held to the roadmap ticks of the readings it names."""
    tasks = {}
    for mark, task in re.findall(r'^- \[([ xX])\] (\d+(?:\.\d+)+-R)(?![\w.-])', roadmap, re.M):
        if task in tasks:
            raise ValueError(f'roadmap names reading task {task} twice')
        tasks[task] = mark
    states = {}
    for name, (state, readings) in sorted(rows.items()):
        unknown = [task for task in readings if task not in tasks]
        if unknown:
            raise ValueError(f'{name}: gate names no roadmap reading task {", ".join(unknown)}')
        owed = [task for task in readings if tasks[task] == ' ']
        if state == 'open' and owed:
            raise ValueError(f'{name}: admission opened before reading {", ".join(owed)}')
        states[name] = state
    return states


def le_objects(data):
    """Each LE object's flags, size and file pages; None for a page not read from the file."""
    def word(offset):
        return struct.unpack_from('<I', data, offset)[0]
    if data[:2] != b'MZ' or len(data) < 0x40 or data[word(0x3C):word(0x3C) + 2] != b'LE':
        raise ValueError('not an LE image')
    le = word(0x3C)
    size, last, total = word(le + 0x28), word(le + 0x2C), word(le + 0x14)
    table, count, pagemap, pages = le + word(le + 0x40), word(le + 0x44), le + word(le + 0x48), word(le + 0x80)
    objects = []
    for index in range(count):
        vsize, _, flags, first, number, _ = struct.unpack_from('<6I', data, table + 24 * index)
        spans = []
        for page in range(number):
            entry = pagemap + 4 * (first - 1 + page)
            logical, kind = int.from_bytes(data[entry:entry + 3], 'big'), data[entry + 3]
            if kind or not logical or logical > total:
                spans.append(None)
                continue
            length = last if logical == total else size
            start = pages + (logical - 1) * size
            spans.append((start, min(length, max(0, len(data) - start))))
        objects.append({'size': vsize, 'flags': flags, 'page': size, 'spans': spans})
    return objects


def file_backed(obj):
    """Bytes of an object read from the file without a gap, from its start."""
    backed = 0
    for span in obj['spans']:
        if span is None:
            break
        backed += span[1]
        if span[1] < obj['page']:
            break
    return backed


def diagnostic_writes(data):
    """The diagnostic marker emissions found in the image's code object."""
    found = []
    # The first object holds the code, whether or not it is marked executable
    # (the Windows 3.0 image's is not; record 0010, section 22.7); the object of its
    # sound and camera parts, where it has one, is marked (record 0056).
    for obj in [o for n, o in enumerate(le_objects(data)) if not n or o['flags'] & 4]:
        code = b''.join(data[start:start + length] for start, length in filter(None, obj['spans']))
        found += [match.group().hex(' ').upper() for match in DIAGNOSTIC_MARKER.finditer(code)]
    return found


def winvxd_value(text):
    """The number the DOS driver's settings parser reads from a value: decimal, leading zeros
    allowed, or hexadecimal after 0x (src/dos/rdcuinit.inc, ini_number); None if invalid."""
    digits, base = (text[2:], 16) if text[:2].lower() == '0x' else (text, 10)
    if not digits or not re.fullmatch('[0-9A-Fa-f]+' if base == 16 else '[0-9]+', digits):
        return None
    return int(digits, base)


def winvxd_selected(settings):
    """The enhanced-mode image a settings file selects, read as the DOS driver's parser does
    (src/dos/rdcuinit.inc, ini_parse_line): only in [RdcUsb], a comment after a blank cut
    off, lines above the limit skipped, and the last line of the name deciding."""
    limit = int(re.search(r'^INI_LINE_MAX\s+equ\s+(\d+)',
                          (ROOT / 'src/dos/rdcuinit.inc').read_text(encoding='ascii'), re.M)[1])
    active, selected = False, None
    size = int(re.search(r'^INI_FILE_MAX\s+equ\s+(\d+)',
                         (ROOT / 'src/dos/rdcuinit.inc').read_text(encoding='ascii'), re.M)[1])
    # A Ctrl+Z ends the file. A longer file is read up to the limit, without the line the
    # limit cuts. A NUL is kept as 7Fh.
    head, end, _ = settings[:size].partition(b'\x1a')
    if not end and len(settings) > size:
        head = head[:head.rfind(b'\n') + 1]
    settings = head.replace(b'\0', b'\x7f')
    for line in settings.removeprefix(b'\xef\xbb\xbf').split(b'\n'):
        line = line.removesuffix(b'\r')
        if len(line) > limit:
            continue
        text = line.decode('latin-1').lstrip(' \t')
        if not text or text[0] in ';#':
            continue
        text = re.split(r'[ \t]+[;#]', text, maxsplit=1)[0].rstrip(' \t')
        if text[0] == '[' and text[-1] == ']':
            active = text.lower() == '[rdcusb]'
            continue
        name, _, value = text.partition('=')
        if active and name.rstrip(' \t').lower() == 'rdcusbdoswinvxd':
            selected = winvxd_value(value.strip(' \t'))
    return selected


def check_map(image, maps):
    """Refuse a link map of the folder maps that is missing or that the build did not name
    as this image's."""
    api = runpy.run_path(str(ROOT / 'scripts/check-imports.py'))
    path = Path(maps) / (image.stem.lower() + '.map')
    if not path.is_file():
        raise ValueError(f'{image.name}: its link map is missing')
    text = path.read_text(encoding='ascii', errors='replace')
    if not api['map_matches'](text, image.read_bytes()):
        raise ValueError(f'{image.name}: its link map does not describe it')
    if not api['map_symbols'](text):
        raise ValueError(f'{image.name}: its link map names no symbol')


def check_release(out, maps, roadmap=None, gate=None, shipped=False):
    """Hold a built out folder to the gate: paired identities, markers, Setup and normal images.

    maps is the folder of the images' link maps. Each map must name its image; it names
    the symbols where a refusal shows service calls that differ."""
    if not maps:
        raise ValueError('the release check needs the folder of the link maps')
    states = check_gate(read_gate(gate or GATE_FILE),
                        Path(roadmap or ROOT / 'docs/roadmap.md').read_text(encoding='ascii'))
    out = Path(out)
    shell = (out / 'dos/RDCUDOS.SYS').read_bytes()
    stamp = b'RDCU DOS identity\0'
    if shell.count(stamp) != 1:
        raise ValueError('RDCUDOS.SYS: lost DOS identity marker')
    at = shell.find(stamp) + len(stamp)
    contract, pins, package = shell[at:at + 4], shell[at + 4:at + 44], shell[at + 44:at + 76]
    # The diagnostic shells keep the shipping identity; their offer carries another package.
    version = read_layout(8)['RDHO_VERSION']
    size = read_layout(8)['RDHO_SIZE']
    offers = [hit.start() for hit in re.finditer(b'RDHO', shell)
              if struct.unpack_from('<H', shell, hit.start() + 6)[0] == version
              and struct.unpack_from('<H', shell, hit.start() + 4)[0] == size]
    if len(offers) != 1 or shell[offers[0] + 16:offers[0] + 52] != contract + package:
        raise ValueError('RDCUDOS.SYS: a diagnostic shell, or its offer differs from its identity')
    if SHELL_TRACE in shell:
        raise ValueError('RDCUDOS.SYS: a diagnostic shell, with the hand-over trace')
    for name in sorted(GATE_IMAGES):
        # A driver that relocates itself (design record 0056): where the maps' folder holds
        # its checked link and the map names the made file's hash as this one, what reads
        # fixup records reads the link.
        image = out / 'win' / name
        linked = Path(maps) / 'linked' / name
        mapped = Path(maps) / (image.stem.lower() + '.map')
        if linked.is_file() and mapped.is_file() and 'Shipped SHA-256: %s' % hashlib.sha256(
                image.read_bytes()).hexdigest() in mapped.read_text(encoding='ascii', errors='replace'):
            image = linked
        elif shipped:
            raise ValueError(f'{name}: not the file the build made to relocate itself')
        data = image.read_bytes()
        # The two links share their DDB; each one's service calls are its own list exactly,
        # and only the 3.1x link calls VTD (record 0010, section 20.2).
        api = runpy.run_path(str(ROOT / 'scripts/check-imports.py'))
        difference = api['service_difference'](image, ROOT / 'scripts/imports', maps)
        if difference:
            raise ValueError(f'{name}: service calls differ from its list (another image under its name?)'
                             + difference)
        if data.count(pins + contract) != 1:
            raise ValueError(f'{name}: lost pin and contract marker, or unlike the DOS shell')
        if data.count(package) != 1:
            raise ValueError(f'{name}: lost package marker, or unlike the DOS shell')
        hooks = diagnostic_writes(data)
        if hooks:
            raise ValueError(f'{name}: diagnostic hook in a normal image: {", ".join(hooks)}')
        # after the checks that name what is wrong with an image; a failure here fails the release
        check_map(image, maps)
    # The pair with the bridge (record 0054) is made to relocate itself the same way, from
    # its own link beside the plain one's: what ships is bound to it too.
    for name, stem in (('RDCUENHB.386', 'rdcuenh'), ('RDCUW30B.386', 'rdcuw30')):
        image = out / 'win' / name
        mapped = Path(maps).parent / (Path(maps).name + 'bt') / (stem + '.map')
        if not shipped or not image.is_file():
            continue
        if not (mapped.parent / 'linked' / name).is_file() or not mapped.is_file() or \
                'Shipped SHA-256: %s' % hashlib.sha256(image.read_bytes()).hexdigest() \
                not in mapped.read_text(encoding='ascii', errors='replace'):
            raise ValueError(f'{name}: not the file the build made to relocate itself')
    # Setup copies only the files it names, and the selector reaches the DOS driver only
    # through a CONFIG.SYS switch or the settings file the user asks Setup for.
    for setup, folder in [(name, 'dos') for name in SETUP_IMAGES] + [('SETUP.EXE', 'win')]:
        data = (out / folder / setup).read_bytes().upper()
        if TRIAL_MARK in data:
            raise ValueError(f'{setup}: a trial build, its enhanced mode gate forced open')
        for name, state in sorted(states.items()):
            if state == 'closed' and name.encode('ascii') in data:
                raise ValueError(f'{setup}: installs {name}, whose admission is closed')
    selected = winvxd_selected((out / 'dos/RDCUSBD.INI').read_bytes())
    for name, state in sorted(states.items()):
        if state == 'closed' and int(GATE_SELECTORS[name][-2:]) == selected:
            raise ValueError(f'RDCUSBD.INI: selects {name}, whose admission is closed')
    print('Release checked: ' + ', '.join(f'{name} {state}' for name, state in sorted(states.items()))
          + '; images paired with the DOS shell, markers present, no diagnostic hook,'
          ' Setup and the settings file install or select no closed image')


def build_transfer_shell(directory, nasm, contract, settings_count):
    directory = directory.resolve()
    shipped = (ROOT / 'out').resolve()
    if directory == shipped or shipped in directory.parents:
        raise ValueError('the transfer diagnostic requires a directory outside out/')
    files = prepare_package(directory, transfer_test=True)
    prepare_locator(directory, nasm, contract, settings_count, transfer_test=True)
    image = directory / 'RDCUDOS.SYS'
    sources = ROOT / 'src/dos'
    subprocess.run([nasm, '-f', 'bin', *TRANSFER_SHELL_FLAGS,
                    f'-I{sources}/', f'-I{ROOT / "src/include"}/', f'-I{directory}/',
                    f'-DRDCU_CONTRACT={contract}', f'-DRDHO_CORE_SETTING_COUNT={settings_count}',
                    '-DRDCU_API_V09=' + (os.environ.get('RDCU_API_V09') or '1'),
                    '-o', str(image), str(sources / 'rdcudos.asm')], check=True, timeout=120)
    data = image.read_bytes()
    layout = read_layout(settings_count)
    at = stamped_offer(data, layout)
    if at < 0 or data[at + 20:at + 52] != package_bytes(files['rdcupkg.h']):
        raise ValueError(f'{image}: transfer diagnostic package ID differs')
    identity = (b'RDCU DOS identity\0' + struct.pack('<I', contract) +
                package_bytes(files['rdcupin.inc']) + package_bytes(package_files()['rdcupkg.h']))
    if data.count(identity) != 1:
        raise ValueError(f'{image}: shipping DOS core identity differs')
    check_locator(data, read_locator(directory), layout, at)
    print(f'{image}: {len(data)} bytes, transfer package ID and locator checked')


# the gate as the installer is compiled with it (rdcupkg.h). RDCU_SETUP_GATE, "31", "30" or
# "31,30", builds a Setup for guest trials as if those rows were open: it carries a mark that
# the release check refuses
TRIAL_MARK = b'RDCU TRIAL GATE'
GATE_DEFINES = {'RDCUENH.386': ('RDCU_GATE_ENH', '31'), 'RDCUW30.386': ('RDCU_GATE_W30', '30')}


def gate_defines(rows, forced):
    words = [w for w in forced.split(',') if w]
    unknown = [w for w in words if w not in [v for _, v in GATE_DEFINES.values()]]
    if unknown or (forced and not words):
        raise ValueError(f'RDCU_SETUP_GATE: not 31 or 30: {", ".join(unknown) or forced}')
    out = [f'-D{macro}={int(rows[name][0] == "open" or vxd in words)}'
           for name, (macro, vxd) in sorted(GATE_DEFINES.items())]
    return out + ['-DRDCU_GATE_GIVEN=1'] + (['-DRDCU_GATE_TRIAL=1'] if words else [])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument('--out', type=Path)
    action.add_argument('--verify', choices=PIN_PATHS)
    action.add_argument('--dos', type=Path)
    action.add_argument('--locator', type=Path,
                        help='write the shell locator header here from the assembled DOS shell')
    action.add_argument('--build-shell', type=Path, help='build the transfer diagnostic DOS shell here')
    action.add_argument('--gate', action='store_true',
                        help='check the enhanced-mode admission gate against the roadmap')
    action.add_argument('--release', type=Path, help='check the built out folder against the gate')
    action.add_argument('--gate-defines', action='store_true',
                        help='the compiler options that give the installer the gate, one a line')
    parser.add_argument('--tree', type=Path)
    parser.add_argument('--shipped', action='store_true',
                        help='--release: every enhanced mode image is the one made to relocate itself')
    parser.add_argument('--maps', type=Path,
                        help='--release (required): the folder of the enhanced mode images\' link maps')
    parser.add_argument('--settings-count', type=int)
    parser.add_argument('--contract', type=lambda value: int(value, 0))
    parser.add_argument('--nasm')
    parser.add_argument('--transfer-test', action='store_true', help='select the diagnostic transfer shell or package')
    parser.add_argument('--package', type=Path,
                        help='the package folder holding the locator header, for --dos')
    args = parser.parse_args()
    if args.release and args.maps is None:
        parser.error('--release requires --maps')
    if args.verify and args.tree is None:
        parser.error('--verify requires --tree')
    if (args.dos or args.locator) and args.settings_count is None:
        parser.error("--dos and --locator require --settings-count")
    if args.dos and (args.contract is None or args.package is None):
        parser.error('--dos requires --contract and --package')
    if args.locator and (args.contract is None or args.nasm is None):
        parser.error('--locator requires --contract and --nasm')
    if args.build_shell and not (args.transfer_test and args.nasm and
                                 args.contract is not None and args.settings_count is not None):
        parser.error('--build-shell requires --transfer-test, --nasm, --contract and --settings-count')
    try:
        if args.gate_defines:
            print('\n'.join(gate_defines(read_gate(), os.environ.get('RDCU_SETUP_GATE', ''))))
        elif args.gate:
            states = check_gate(read_gate(), (ROOT / 'docs/roadmap.md').read_text(encoding='ascii'))
            print('Gate checked: ' + ', '.join(f'{name} {state}' for name, state in sorted(states.items())))
        elif args.release:
            check_release(args.release, maps=args.maps, shipped=args.shipped)
        elif args.build_shell:
            build_transfer_shell(args.build_shell, args.nasm, args.contract, args.settings_count)
        elif args.verify:
            pin = read_pin(ROOT / f'src/dos/{args.verify}.commit')
            verify_inputs(args.tree, pin, PIN_PATHS[args.verify])
            print(pin)
        elif args.dos:
            check_dos(args.dos, args.contract, args.settings_count, args.package)
        elif args.locator:
            prepare_locator(args.locator, args.nasm, args.contract, args.settings_count, args.transfer_test)
        else:
            prepare_package(args.out, transfer_test=args.transfer_test)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f'{error}\n')


if __name__ == '__main__':
    main()
