# poolsplit.py - design record 0037, step 3: the heap and DMA pages for the
# xHCI core, worked out on the build host (question 999), and the split the
# driver makes held to it. Run by scripts/build.ps1 and build.sh (a failure
# stops the build), or standalone:
#
#   python tests/dos-host/poolsplit.py [--repo DIR] --core DIR --class DIR
#       --wcl WCL386 --host nt|linux --work DIR [--queue-ms N]
#
# It reads the pool's default from src/dos/rdcudos.asm's and src/boot/
# rdcuboot.asm's CORE_POOL, /POOL:n's least and most from the generated key
# table, the shell's smaller sizes from rdcuinit.inc and the heap's share from
# src/dos/rdcuos.c's rdcu_os_init. It fails unless the heap and the DMA pages
# the driver makes of the default pool, of the most of /POOL:n, and of the
# smaller sizes taken with sound and cameras left out (with no xHCI and with
# one) hold the model's peaks with every block found by the allocators' rules
# (the xHCI blocks' 2 GB line kept wherever it falls in the pool), and unless
# the two defaults are one size and the least is the size with no xHCI
# (record 0055, section 5).
#
# The cores' figures are read from the pinned sources at every run, none of
# them kept here: the structures' sizes from poolsizes.c, built with the
# image's packing against the cores' headers, and the figures a core keeps in
# its own .c file from its #define lines (source_values). A name that is gone,
# or whose value this file cannot work out, stops the build. The figures
# marked estimate below, and the readings of guests, are this file's own.
import argparse
import ast
import os
import re
import subprocess
import sys

PAGE = 4096
KB = 1024
SEGMENT = 65536              # no isochronous ring crosses a multiple of this

# The .c files that keep figures of their own, and what is read from each.
CORE_VALUES = {
    'src/ehci/hcehci.c': ('EISO_DESC', 'EISO_MAX_DESC', 'ISO_DESC_SIZE', 'ISO_RESERVE'),
    'src/ohci/hcohci.c': ('OISO_MAX_PACKETS', 'OISO_DEFAULT_PACKETS', 'TD_SIZE', 'OHCI_ED_SIZE'),
    'src/uhci/hcuhci.c': ('UISO_TDS', 'TD_SIZE', 'UHCI_MAX_XFER'),
}
# The isochronous records a core keeps in its .c file, sized by building their
# typedefs with the #define lines before them (core_types).
CORE_TYPES = {'src/ohci/hcohci.c': ('OISO',), 'src/ehci/hcehci.c': ('EISO', 'ETT'), 'src/uhci/hcuhci.c': ('UISO',)}

# The configuration the default pool is sized by (dos-driver-limits.md): eight
# controllers and thirteen devices, two xHCIs among them (question 999).
XHCI_COUNT = 2
DEV_COUNT = 13
PIPES_PER_DEV = 1            # estimate: one endpoint beside endpoint 0, which the device holds

# The non-xHCI cores' heap and the class cores' heap, carried over from record
# 0002, section 4.6 (one xHCI-interim controller, no class driver: about
# 250 KB of heap beside 155 DMA pages), the interim core's own size (22,892
# bytes, design record 0037) taken out and the class cores added: estimate.
OTHER_HEAP = 250 * KB - 22892 + 150 * KB
OTHER_DMA_PAGES = 155

# A PC with one controller, a sound device attached and nothing open: the
# driver's own figure lines in guests (docs/testing/dos-audio-size.md, "The
# pool with the deep queues"), the sound bridge's block in the heap.
READ_IDLE = {
    'UHCI': (321568, 9), 'OHCI': (317440, 4), 'EHCI': (491712, 17), 'xHCI': (713536, 43),
}
STICK_PAGES = 20             # a stick behind an EHCI with its storage buffer: a guest reading
STICK_HEAP = 80 * KB         # estimate: its 64 KB data block and its records

# The camera planner's streams at 125 us (src/common/rdcucamp.c), each as
# the frame buffer's bytes, the transfers, the packets of each and the
# packet's bytes: 320 by 240 YUY2 at 1,024 bytes a microframe, Motion-JPEG
# 640 by 480 at 2,048, and YUY2 640 by 480 at 3,072 as a queue of 112 ms would
# need it (core record 0063, section 16.4), which the planner refuses.
CAMERA_SMALL = (320 * 240 * 2 + 4096, 15, 64, 1024)
CAMERA_JPEG = (640 * 480 + 65536 + 4096, 29, 32, 2048)
CAMERA_LARGE = (640 * 480 * 2 + 4096, 14, 64, 3072)

# The host's asks of the sound engine (rdcuclb.c, audio_queue and
# audio_admit): a queue of 150 ms with room to grow, held against a service
# lateness of 93 ms, a refill of 2 ms and a restart lead of 8 frames.
SOUND_MS = 150
SOUND_LATE_MS = 93 + 2 + 8
MAX_TRANSFER = 65536         # the adapter's largest (rdcuclac.h); UHCI's own on UHCI, since an
                             # isochronous transfer is given to the core whole
FEEDBACK_UFRAMES = 8         # a feedback endpoint served every 1 ms: bInterval 1 at full speed
                             # (USB Audio 1.0, section 4.6.2.1), and the high-speed model's

BUILD_MAX = 6592             # KB, the shipped /POOL:n maximum

# A heap block's header (rdcuos.c, struct hblk): the allocator rounds each
# block's bytes, header included, up to a multiple of 16.
HBLK = 16

# The boundary the xHCI start asks for its block and its scratch
# (xhci_adapt.c, XHCI_ADAPT_DMA_BOUNDARY), which rdcusvc.c's RdcuSvcDmaAlloc
# keeps as asked (rdcuos.c, rdcu_dma_take_within); below 4 GB its one
# multiple is the 2 GB line.
XHCI_BOUNDARY_LINE = 0x80000000


def _value(text, names, path, depth=0):
    # A #define's value: integers, + - * / and names of the same file.
    if depth > 16:
        sys.exit('poolsplit: %s: a #define refers to itself' % path)
    text = re.sub(r'/\*.*?\*/', '', text).strip()
    text = re.sub(r'\b(0[xX][0-9A-Fa-f]+|[0-9]+)[uUlL]+\b', r'\1', text)

    def work(node):
        if isinstance(node, ast.Expression):
            return work(node.body)
        if isinstance(node, ast.Constant) and type(node.value) is int:
            return node.value
        if isinstance(node, ast.Name) and node.id in names:
            return _value(names[node.id], names, path, depth + 1)
        if isinstance(node, ast.BinOp):
            left, right = work(node.left), work(node.right)
            if isinstance(node.op, ast.Add):
                return left + right
            if isinstance(node.op, ast.Sub):
                return left - right
            if isinstance(node.op, ast.Mult):
                return left * right
            if isinstance(node.op, ast.Div):
                return left // right
        raise ValueError
    try:
        return work(ast.parse(text, mode='eval'))
    except (SyntaxError, ValueError):
        sys.exit('poolsplit: %s: no figure in "%s"' % (path, text))


def source_values(tree, wanted):
    values = {}
    for path, names in wanted.items():
        with open(os.path.join(tree, path), 'rb') as f:
            text = f.read().decode('latin-1').replace('\r\n', '\n')
        rows = re.findall(r'^#define[ \t]+(\w+)[ \t]+([^\n]*)$', text, re.M)
        defines = dict(rows)
        for name in names:
            if len([1 for row in rows if row[0] == name]) != 1:
                sys.exit('poolsplit: %s: not one #define of %s' % (path, name))
            values[os.path.basename(path)[:-2] + '.' + name] = _value(defines[name], defines, path)
    return values


def core_types(core, work):
    # For each record of CORE_TYPES, a unit of the #define lines and struct
    # typedefs of its .c file up to the record's own, and a function giving
    # its size. Each in a unit of its own, since the cores' names clash.
    units = []
    for path, names in CORE_TYPES.items():
        with open(os.path.join(core, path), 'rb') as f:
            text = f.read().decode('latin-1').replace('\r\n', '\n')
        last = 0
        for name in names:
            end = re.search(r'\}\s*' + name + r'\s*;', text)
            if end is None:
                sys.exit('poolsplit: %s: no typedef of %s' % (path, name))
            last = max(last, end.end())
        lines = re.sub(r'/\*.*?\*/', '', text[:last], flags=re.S).split('\n')
        keep, i = [], 0
        while i < len(lines):
            if re.match(r'\s*#\s*define\b', lines[i]):
                keep.append(lines[i])
                while keep[-1].rstrip().endswith('\\'):
                    i += 1
                    keep.append(lines[i])
            elif re.match(r'\s*typedef\s+struct\s+\w*\s*\{', lines[i]):
                keep.append(lines[i])
                while not re.match(r'\s*\}\s*\w+', keep[-1]):
                    i += 1
                    keep.append(lines[i])
            i += 1
        unit = os.path.join(work, 'pool%s.c' % names[0].lower())
        with open(unit, 'w', encoding='ascii') as f:
            f.write('#include "usbnt.h"\n%s\n' % '\n'.join(keep))
            for name in names:
                f.write('unsigned long pool_size_%s(void) { return sizeof(%s); }\n' % (name, name))
        units.append(unit)
    # The shared device layer's request, from the cores' own header.
    unit = os.path.join(work, 'poolxfer.c')
    with open(unit, 'w', encoding='ascii') as f:
        f.write('#include "usbnt.h"\n')
        for name in ('USB_XFER', 'USB_ISO_PACKET'):
            f.write('unsigned long pool_size_%s(void) { return sizeof(%s); }\n' % (name, name))
    units.append(unit)
    return units


def adapter_types(repo, work):
    # The adapter's slot and pipe records (rdcuclad.c), built from the file's
    # head up to the end of struct RdcuClPipe, with its own includes.
    with open(os.path.join(repo, 'src/adapt/rdcuclad.c'), 'rb') as f:
        text = f.read().decode('latin-1').replace('\r\n', '\n')
    end = re.search(r'\nstruct RdcuClPipe \{.*?\n\};', text, flags=re.S)
    if end is None:
        sys.exit('poolsplit: src/adapt/rdcuclad.c: no struct RdcuClPipe')
    unit = os.path.join(work, 'pooladapt.c')
    with open(unit, 'w', encoding='ascii') as f:
        f.write(text[:end.end()] + '\nunsigned long pool_size_AD_SLOT(void) { return sizeof(AD_SLOT); }\n'
                'unsigned long pool_size_AD_PIPE(void) { return sizeof(struct RdcuClPipe); }\n')
    return [unit]


def probe_values(repo, core, classes, wcl, host, work):
    # poolsizes.c built by the build's own compiler, and its lines read.
    os.makedirs(work, exist_ok=True)
    exe = os.path.join(work, 'poolsizes.exe' if host == 'nt' else 'poolsizes')
    if os.path.exists(exe):
        os.remove(exe)
    folders = ([(core, 'src/include'), (core, 'src/common'), (core, 'src/xhci')]
               + [(classes, 'src/' + name) for name in ('include', 'class/audio', 'class/midi', 'common')]
               + [(repo, 'src/' + name) for name in ('include', 'common', 'adapt', 'dos')])
    argv = [wcl, '-q', '-bt=' + host, '-l=' + host, '-zp4', '-wx', '-we', '-DRDCU_ON_CONTRACT', '-DRDCU_DOS_AUDIO']
    argv += ['-I' + os.path.join(os.path.abspath(tree), name) for tree, name in folders]
    argv += ['-fe=' + os.path.basename(exe), os.path.join(os.path.abspath(repo), 'tests/dos-host/poolsizes.c')]
    argv += core_types(core, os.path.abspath(work)) + adapter_types(repo, os.path.abspath(work))
    built = subprocess.run(argv, cwd=work, capture_output=True, text=True, timeout=120)
    if built.returncode != 0:
        sys.exit('poolsplit: poolsizes.c does not build:\n' + built.stdout + built.stderr)
    out = subprocess.run([os.path.abspath(exe)], capture_output=True, text=True, timeout=60, check=True).stdout
    return {name: int(value) for name, value in
            (line.rsplit('=', 1) for line in out.splitlines() if line)}


def sound_plan(rate, frame, capacity, uframes, most, limit_ms=0, largest=MAX_TRANSFER):
    # rdcuaues.c, EsPlan, with rdcuaupl.c's RdcuUacPlanQueue, for a wire
    # frame of `frame` bytes: the packets a transfer, its microseconds, the
    # transfers queued and the most they may grow to.
    count = max(32 // uframes, 8) if uframes < 8 else 4
    span = count * uframes * 125
    while count > 1 and count * capacity > largest:
        count, span = count // 2, span // 2
    queued = min((SOUND_MS * 1000 + span - 1) // span, most)
    while queued > most // 2 and count * 2 <= 32 and count * 2 * capacity <= largest:
        count, span = count * 2, span * 2
        queued = min((SOUND_MS * 1000 + span - 1) // span, most)
    ms = (span + 999) // 1000
    size = (rate * frame * ms + 999) // 1000
    size = min(size + (size + 7) // 8 + frame * count, capacity * count)
    ring = min((SEGMENT // 4 * frame - size) // size, most)
    if limit_ms:
        ring = min(ring, max(2, limit_ms * 1000 // span))
    return count, span, min(max(queued, 2), ring), ring


def packets(ms, uframes, low, high):
    # The cores' grant for a setting and a service interval (record 0063,
    # sections 15.1.1 and 16.1): the time rounded up, eight more, clamped.
    return max(low, min(high, (ms * 8 + uframes - 1) // uframes + 8))


class Model:
    """The blocks the pinned cores take, for one value of RdcUsbIsoQueueMs."""

    def __init__(self, repo, core, classes, wcl, host, work, queue_ms=None):
        self.v = v = probe_values(repo, core, classes, wcl, host, work)
        v.update(source_values(core, CORE_VALUES))
        self.queue_ms = self.default_queue_ms(repo) if queue_ms is None else queue_ms
        self.xhci_block = v['XHCI_HC_BYTES_FOR_SCRATCHPADS(64)']
        # The records of a device and of a pipe (xhci_enumctl.c,
        # hcdDeviceNew; xhci_cfgctl.c, hcdCfgPipeAttempt; xhci_adapt.c,
        # HcdDeviceHostBytes and HcdPipeHostBytes).
        host = v['HCD_PIPE_XFERS'] * v['HCD_XFER_HOST'] + v['HCD_PIPE_HOST']
        self.dev_bytes = v['HCD_USB_DEVICE'] + v['HCD_DEVICE_HOST'] + host
        self.pipe_bytes = v['HCD_PIPE'] + host
        deep = v['HCD_ISO_DEEP_XFERS']
        self.deep_pipe_bytes = (v['HCD_PIPE'] + (deep - v['HCD_PIPE_XFERS']) * v['HCD_XFER']
                                + deep * v['HCD_XFER_HOST'] + v['HCD_PIPE_HOST'])

    @staticmethod
    def default_queue_ms(repo):
        with open(os.path.join(repo, 'src/dos/rdcuikey.inc'), 'rb') as f:
            m = re.findall(r'^RDCU_INI_ISOQUEUEMS_DEFAULT\s+equ\s+(\d+)', f.read().decode('ascii'), re.M)
        if len(m) != 1:
            sys.exit('poolsplit: rdcuikey.inc: no default for RdcUsbIsoQueueMs')
        return int(m[0])

    # Isochronous rings: the DMA blocks and the heap blocks one pipe takes.
    # A block is (bytes, alignment, boundary), the boundary 0 for none.
    def ring(self, kind, uframes, feedback=False, pad=False):
        # The pages and heap one pipe's ring takes. Rings of the cores' pool
        # (dmapool.c) take blocks of a size class, many to a page; counted
        # as if the class had no free block left, the most they can take.
        v = self.v
        n = self.grant(kind, uframes, feedback)
        if kind == 'UHCI':
            return pool_pages([(v['hcuhci.TD_SIZE'], v['hcuhci.UISO_TDS'])]), [v['UISO']]
        if kind == 'OHCI':
            # hcohci.c, IsoOpen: the ED and the ITDs with their dummy tail.
            tds = n + 1
            return (pool_pages([(v['hcohci.OHCI_ED_SIZE'], 1), (v['hcohci.TD_SIZE'], tds)]),
                    [v['OISO'] + tds * (4 + 4 + (2 if tds > 256 else 1) + 2)])
        if kind in ('EHCI split', 'EHCI'):
            # hcehci.c, IsoAlloc: a ring of EISO_DESC from the pool, a larger
            # one in whole pages.
            size = v['hcehci.ISO_DESC_SIZE']
            dma = (pool_pages([(size, n)]) if n == v['hcehci.EISO_DESC']
                   else pages(n * size))
            return dma, [v['EISO'] + n * 8]
        # xhci_rec.h, HcdIsoDeepBytes: whole pages, and one after the ring for
        # a controller that prefetches past its end.
        size = (page_count((2 * n + 3) * v['XHCI_TRB_BYTES']) + (1 if pad else 0)) * PAGE
        return ([(size, PAGE, SEGMENT)],
                [self.deep_pipe_bytes + ((v['HCD_ISO_DEEP_MOST_XFERS'] - v['HCD_ISO_DEEP_XFERS']) *
                                         (v['HCD_XFER'] + v['HCD_XFER_HOST']) if n > v['HCD_ISO_DEEP_PACKETS'] else 0),
                 v['XHCI_OFFSET_OF(HCD_ISO_ARENA, Slots)'] + n * v['XHCI_ISO_SLOT']])

    def grant(self, kind, uframes, feedback=False):
        # The packets one pipe holds, alone on its controller.
        v, ms = self.v, self.queue_ms
        if kind == 'UHCI':
            return v['hcuhci.UISO_TDS']
        if kind == 'OHCI':
            return packets(ms, uframes, v['hcohci.OISO_DEFAULT_PACKETS'], v['hcohci.OISO_MAX_PACKETS'])
        if kind == 'EHCI' and not feedback:
            return packets(ms, uframes, v['hcehci.EISO_DESC'], v['hcehci.EISO_MAX_DESC'])
        if kind == 'xHCI':
            # xhci_cfgctl.c, hcdCfgIsoDeepGrant: a private ring where it gives
            # more than setting zero, whose page ring holds up to
            # XHCI_XFER_MAX_ISO_PAGE_PACKETS. The model holds only settings
            # whose target passes that (main refuses the others).
            # Only an interval of 125 us may pass HCD_ISO_DEEP_PACKETS.
            most = v['XHCI_XFER_MAX_ISO_QUEUE_PACKETS'] if uframes == 1 else v['HCD_ISO_DEEP_PACKETS']
            target = packets(ms, uframes, 1, most)
            trbs = v['HCD_ISO_DEEP_MOST_TRBS'] if target > v['HCD_ISO_DEEP_PACKETS'] else v['HCD_ISO_DEEP_TRBS']
            target = min(target, (trbs - 3) // 2)
            if target <= v['XHCI_XFER_MAX_ISO_PAGE_PACKETS']:
                sys.exit('poolsplit: RdcUsbIsoQueueMs %d gives an xHCI pipe of %d us setting zero\'s ring, '
                         'which this model does not hold' % (ms, uframes * 125))
            return target
        return v['hcehci.EISO_DESC']

    def reserve(self, kind, uframes, feedback=False):
        # What an EHCI open above the usual ring proves is left (hcehci.c).
        if kind == 'EHCI' and self.grant(kind, uframes, feedback) > self.v['hcehci.EISO_DESC']:
            return [('reserve', self.v['hcehci.ISO_RESERVE'])]
        return []

    # A stream is what it takes in order: ('packets', queued, grant),
    # ('timing', ms queued), ('heap', bytes) of a class core, which may come
    # from the pages, ('core', bytes) of a controller core or the adapter,
    # which may not (rdcusvc.c, RdcuSvcMemAlloc), ('dma', block), ('reserve',
    # pages) or ('open', bytes a transfer, the most the core takes whole).
    def sound(self, kind, form, uframes=8, pad=False):
        # One sound function playing: the engine's buffer, then for its data
        # and its feedback pipe the adapter's slots and the core's ring
        # (rdcuaues.c, RdcuAuEsStart; rdcuclad.c, RdcuClPipeOpen). `form` is
        # the rate, the frame's bytes and the endpoint's packet.
        v = self.v
        count, span, queued, ring = sound_plan(*form, uframes, v['RDCUAU_ES_DATA_MAX'],
                                               128 if kind == 'EHCI split' else 0,
                                               v['hcuhci.UHCI_MAX_XFER'] if kind == 'UHCI' else MAX_TRANSFER)
        slot, back = count * form[2], v['RDCUAU_ES_FB_PACKETS'] * 4
        charge = count + ((slot - 1) // PAGE if kind == 'xHCI' else 0)
        if kind == 'UHCI' and slot > v['hcuhci.UHCI_MAX_XFER']:
            # rdcuclad.c, RdcuClPipeOpen: an isochronous transfer is given to
            # the core whole, and UHCI's is at most UHCI_MAX_XFER.
            return [('open', slot, v['hcuhci.UHCI_MAX_XFER'])]
        # The engine's record at its first start, then its buffer (rdcuaucl.c,
        # RdcuAuStart; rdcuaues.c, RdcuAuEsStart).
        steps = [('core', v['RDCUAU_ES']), ('heap', ring * slot + v['RDCUAU_ES_FB_SLOTS'] * back)]
        # xHCI makes both pipes' rings when the engine selects the alternate,
        # before the adapter's slots (rdcuaues.c, EsSelect; xhci_cfgctl.c);
        # the other cores make each ring when its pipe opens, after its slots.
        cores = []
        for feedback, every in ((False, uframes), (True, FEEDBACK_UFRAMES)):
            dma, heap = self.ring(kind, every, feedback, pad)
            dma = [('dma', block) for block in dma]
            if kind == 'xHCI':
                # xhci_cfgctl.c: the pipe's record, its ring, its arena.
                cores.append([('core', heap[0])] + dma + [('core', heap[1])])
            elif kind == 'EHCI split':
                # hcehci.c, IsoOpen: the ring, then a translator's budget.
                cores.append([('core', bytes_) for bytes_ in heap] + dma + [('core', v['ETT'])])
            else:
                cores.append([('core', bytes_) for bytes_ in heap] + dma + self.reserve(kind, every, feedback))
        if kind == 'xHCI':
            steps += cores[0] + cores[1]
        for index, (slots, size, packets) in enumerate(((ring, slot, count),
                                                        (v['RDCUAU_ES_FB_SLOTS'], back, v['RDCUAU_ES_FB_PACKETS']))):
            # rdcuclad.c, RdcuClPipeOpen: the pipe's record, its slots with
            # each one's packet list in one block, then each bounce buffer.
            steps += [('core', v['AD_PIPE']), ('core', slots * (v['AD_SLOT'] + packets * v['RDCU_ISO_PACKET']))]
            steps += [('dma', (size, PAGE, boundary(size)))] * slots
            if kind != 'xHCI':
                steps += cores[index]
        # Each transfer's request as it is first submitted (camera, below).
        for slots, packets in ((queued, count), (v['RDCUAU_ES_FB_SLOTS'], v['RDCUAU_ES_FB_PACKETS'])):
            steps += ([('core', v['XHCI_ADAPT_NODE'])] if kind == 'xHCI' else
                      [('core', v['USB_XFER']), ('core', packets * v['USB_ISO_PACKET'])]) * slots
        # The host's admission, after the engine has taken it all (rdcuaues.c,
        # RdcuAuEsStart; rdcuclb.c, audio_admit).
        return steps + [('packets', charge * queued, self.grant(kind, uframes)),
                        ('timing', queued * span // 1000)]

    def camera(self, form, kind='EHCI', pad=False):
        # The class core's three frames, the core's ring, made when the
        # alternate is selected (rdcudev.c, the interface's endpoints
        # reserved), the adapter's pipe record and slot table, its bounce
        # buffer for each transfer, the class core's transfer table and its
        # own buffer for each transfer (rdcuvdco.c, StartNow; rdcuclad.c,
        # RdcuClPipeOpen).
        v = self.v
        frame, transfers, packets, size = form
        transfer = packets * size
        ring, heap = self.ring(kind, 1, pad=pad)
        steps = [('packets', transfers * packets, self.grant(kind, 1))] + [('heap', frame)] * 3
        steps += [('core', bytes_) for bytes_ in heap] + [('dma', block) for block in ring] + self.reserve(kind, 1)
        steps += [('core', v['AD_PIPE']), ('core', transfers * (v['AD_SLOT'] + packets * v['RDCU_ISO_PACKET']))]
        steps += [('dma', (transfer, PAGE, boundary(transfer)))] * transfers
        # The shared device layer's request and its packet list for each
        # transfer (rdcudev.c, TakeReq and Submit), one request at the pipe's
        # open and the rest as each is first submitted; xHCI's own node for
        # each transfer (xhci_adapt.c, xhciAdaptXferSubmitIn).
        spare = [] if kind == 'xHCI' else [('core', v['USB_XFER'])]
        node = [('core', v['XHCI_ADAPT_NODE'])] if kind == 'xHCI' else spare
        lists = [] if kind == 'xHCI' else [('core', packets * v['USB_ISO_PACKET'])]
        return (steps + spare + [('heap', transfers * (128 + packets * v['RDCU_ISO_PACKET']))]
                + [('heap', transfer)] * transfers + (node + lists) * transfers)

    # The sizing configuration's start: its blocks in the order the start and
    # the enumeration allocate them, no stream open.
    def heap_blocks(self, xhci=XHCI_COUNT):
        v = self.v
        blocks = []
        for _ in range(xhci):
            blocks += [v['XHCI_CORE'], v['XHCI_ADAPT_CTL']]
        for _ in range(DEV_COUNT):
            blocks.append(self.dev_bytes)
            blocks.extend([self.pipe_bytes] * PIPES_PER_DEV)
        blocks.append(OTHER_HEAP)
        return blocks

    def dma_blocks(self, xhci=XHCI_COUNT):
        # In the order of the start (rdcuhcc.c, start_order: EHCI, UHCI,
        # OHCI, then xHCI): the other cores' pages first, one block, then each
        # xHCI's block, its scratch and its event segment (HcdSvcEventRing).
        v = self.v
        blocks = [(OTHER_DMA_PAGES * PAGE, PAGE, 0)]
        for _ in range(xhci):
            blocks.append((self.xhci_block, PAGE, XHCI_BOUNDARY_LINE))
            blocks.append((v['HCD_SCRATCH_BYTES'], PAGE, XHCI_BOUNDARY_LINE))
            blocks.append((v['XHCI_EVENT_RING_ISO_BYTES'], SEGMENT, SEGMENT))
        return blocks

    def heap_peak(self, xhci=XHCI_COUNT):
        # rdcuos.c, rdcu_heap_alloc: first-fit of (size + header), rounded up
        # to 16. The blocks are made in order and none is freed at the peak,
        # so no run is lost.
        return sum(heap_bytes(size) for size in self.heap_blocks(xhci))


def boundary(size):
    # rdcuclad.c, AdBoundary: the power of two, a page at least, that holds it.
    bound = PAGE
    while bound < size:
        bound *= 2
    return bound


def pool_pages(blocks):
    # dmapool.c, PoolAlloc: each size rounded to its class, a power of two
    # from 32 bytes; a new page for a class that has no free block.
    classes = {}
    for size, count in blocks:
        cls = 32
        while cls < size:
            cls *= 2
        classes[cls] = classes.get(cls, 0) + count
    return [(PAGE, PAGE, 0)] * sum((count * cls + PAGE - 1) // PAGE for cls, count in classes.items())


def pages(size):
    # A ring of single pages, each its own block.
    return [(PAGE, PAGE, 0)] * page_count(size)


def page_count(size):
    return (size + PAGE - 1) // PAGE


def heap_bytes(size):
    return (size + HBLK + 15) & ~15


def dma_peak(blocks):
    # rdcuos.c, rdcu_dma_take: whole pages; at the peak none is given back.
    return sum(page_count(size) for size, _, _ in blocks)


def take(used, block, first):
    # rdcuos.c, dma_take over the DMA pages, the region's first page at
    # physical page `first`: first fit at the alignment; a block that would
    # cross a multiple of its boundary moves to the multiple. The block's first
    # page, or -1.
    size, align, boundary = block
    n, step = page_count(size), align // PAGE
    total, b = len(used), 0
    while b + n <= total:
        if used[b]:
            b = used.find(0, b)
            if b < 0:
                break
            continue
        e = used.find(1, b)
        if e < 0:
            e = total
        s = b + (-(first + b)) % step
        while boundary and s + n <= e:
            start = (first + s) * PAGE
            end = start + size - 1
            if start // boundary == end // boundary:
                break
            s = end // boundary * boundary // PAGE - first
            s += (-(first + s)) % step
        if s + n <= e:
            used[s:s + n] = b'\x01' * n
            return s
        b = e
    return -1


def dma_fits(blocks, count, first):
    used = bytearray(count)
    return all(take(used, block, first) >= 0 for block in blocks)


def dma_fits_anywhere(blocks, count):
    # The pool's physical place is the XMS driver's: every place in a 64 KB
    # window, and the 2 GB line at any page of the DMA pages.
    line = XHCI_BOUNDARY_LINE // PAGE
    return (all(dma_fits(blocks, count, 0x1000 + at) for at in range(SEGMENT // PAGE))
            and all(dma_fits(blocks, count, line - at) for at in range(1, count)))


def dma_worst(blocks):
    # The fewest DMA pages that hold every block wherever the pool lies.
    count = dma_peak(blocks)
    while not dma_fits_anywhere(blocks, count):
        count += 1
    return count


class Pool:
    """One pool as rdcuos.c splits it, for a PC with some of it in use."""

    BIG = 65536              # rdcuos.c, RDCU_BIG_MIN: the class cores' large blocks
    KEEP = 32816             # rdcutest.h, RDCU_BIG_KEEP: the heap such a block leaves while the pages have a run
    PAGES_KEEP = 16          # rdcutest.h, RDCU_BIG_PAGES_KEEP: the run it leaves while the heap has one

    def __init__(self, heap, count, first, base_heap, base_blocks):
        self.heap, self.first, self.used = heap - base_heap, first, bytearray(count)
        self.why = '' if self.heap >= 0 and all(self.dma(block) for block in base_blocks) else 'start'

    def copy(self):
        # The same pool, for another stream to be placed in.
        other = Pool.__new__(Pool)
        other.heap, other.first, other.used, other.why = self.heap, self.first, bytearray(self.used), self.why
        return other

    def dma(self, block):
        return take(self.used, block, self.first) >= 0

    def keeps_run(self, count):
        # rdcuos.c, dma_keeps_run: a run left after the first that holds count gave them.
        for run in (len(run) for run in bytes(self.used).split(b'\x01')):
            if run >= count:
                run, count = run - count, len(self.used) + 1
            if run >= self.PAGES_KEEP:
                return True
        return False

    def give(self, steps):
        # Each step placed by the allocators' rules; a large block the heap
        # cannot hold comes from the pages, and a reserve is seen and left.
        for step in steps if not self.why else ():
            if step[0] == 'open' and step[1] > step[2]:
                self.why = 'open'
            elif step[0] == 'packets' and step[1] > step[2]:
                self.why = 'grant'
            elif step[0] == 'timing' and step[1] <= SOUND_LATE_MS:
                self.why = 'timing'
            elif step[0] == 'heap' and step[1] >= self.BIG and self.heap - step[1] < self.KEEP \
                    and (self.keeps_run(page_count(step[1])) or heap_bytes(step[1]) > self.heap) \
                    and self.dma((step[1], PAGE, 0)):
                pass
            elif step[0] in ('heap', 'core') and heap_bytes(step[1]) <= self.heap:
                self.heap -= heap_bytes(step[1])
            elif step[0] == 'core' or (step[0] == 'heap' and (step[1] < self.BIG or not self.dma((step[1], PAGE, 0)))):
                self.why = 'heap'
            elif step[0] == 'dma' and not self.dma(step[1]):
                self.why = 'pages'
            elif step[0] == 'reserve' and self.used.count(0) < step[1]:
                self.why = 'queue'
            if self.why:
                break
        return self.why


def planner_shortfalls(repo, model):
    # The camera planner's own figures for a controller core's pipe
    # (src/common/rdcucamp.h) against this model of the pinned cores: what is
    # too low there offers a mode whose start fails. The xHCI figures are the
    # ones the planner needs for a grant of RDCU_CAM_XHCI_PACKETS.
    with open(os.path.join(repo, 'src', 'common', 'rdcucamp.h'), 'rb') as f:
        text = f.read().decode('ascii')
    said = {name: int(value) for name, value in
            re.findall(r'^#define RDCU_CAM_(\w+) (\d+)UL\b', text, re.M)}
    v, out = model.v, []

    def least(name, need):
        if said[name] < need:
            out.append('RDCU_CAM_%s is %d, the core takes %d' % (name, said[name], need))
    for kind in ('UHCI', 'OHCI', 'EHCI split'):
        _, heap = model.ring(kind, 8, pad=True)
        least('PIPE_HEAP', sum(heap_bytes(size) for size in heap + ([v['ETT']] if kind == 'EHCI split' else [])))
    dma, heap = model.ring('xHCI', 1, pad=True)
    least('XHCI_RING', dma_peak(dma) * PAGE)
    least('XHCI_HEAP', sum(heap_bytes(size) for size in heap))
    least('REQUEST', v['USB_XFER'])
    least('REQUEST_PACKET', v['USB_ISO_PACKET'])
    least('XHCI_NODE', v['XHCI_ADAPT_NODE'])
    least('XHCI_LEAST', (2 * said['XHCI_LESS'] + 3) * v['XHCI_TRB_BYTES'])
    # EHCI's ring the planner works out as the core does, from these.
    least('EHCI_HEADER', v['EISO'])
    least('EHCI_RESERVE', v['hcehci.ISO_RESERVE'])
    for name, value in (('EHCI_USUAL', v['hcehci.EISO_DESC']), ('EHCI_MOST', v['hcehci.EISO_MAX_DESC']),
                        ('EHCI_PAGE', PAGE // v['hcehci.ISO_DESC_SIZE']),
                        ('XHCI_MOST', model.grant('xHCI', 1))):
        if said[name] != value:
            out.append('RDCU_CAM_%s is %d, the core has %d' % (name, said[name], value))
    return out


def runtime(repo):
    # The driver's own figures: the defaults, the switch's bounds and the
    # heap's divisor, read from the sources that set them.
    def one(path, pattern):
        with open(os.path.join(repo, path), 'rb') as f:
            text = f.read().decode('ascii')
        m = re.findall(pattern, text, re.M)
        if len(m) != 1:
            sys.exit('poolsplit: %s: %d lines match %r' % (path, len(m), pattern))
        return int(m[0])

    def one2(path, pattern):
        with open(os.path.join(repo, path), 'rb') as f:
            text = f.read().decode('ascii')
        m = re.findall(pattern, text, re.M)
        if len(m) != 1:
            sys.exit('poolsplit: %s: %d lines match %r' % (path, len(m), pattern))
        return int(m[0][0]), int(m[0][1])
    return {
        'default': one('src/dos/rdcudos.asm', r'^CORE_POOL\s+equ\s+(\d+) \* 1024'),
        'loader': one('src/boot/rdcuboot.asm', r'^CORE_POOL\s+equ\s+(\d+) \* 1024'),
        'least': one('src/dos/rdcuikey.inc', r'^RDCU_INI_DOSPOOLKB_MIN\s+equ\s+(\d+)'),
        # the shell's own sizes for a PC with sound and cameras left out (record 0055, section 5)
        'no_xhci': one('src/dos/rdcuinit.inc', r'^\s+mov eax, (1536) \* 1024'),
        'one_xhci': one('src/dos/rdcuinit.inc', r'^\s+mov eax, (2560) \* 1024'),
        'most': one('src/dos/rdcuikey.inc', r'^RDCU_INI_DOSPOOLKB_MAX\s+equ\s+(\d+)'),
        'share': one2('src/dos/rdcuos.c', r'^\s+u32 heap = \(pool_size / (\d+) \* (\d+)\) & ~4095UL'),
    }


def self_test():
    # The model's own rules on placements worked out by hand: first fit, the
    # alignment, a move to the boundary, a hole used later; then a large
    # block the heap cannot hold, a small one, and a reserve that is short.
    used = bytearray(40)
    blocks = [(PAGE, PAGE, 0), (SEGMENT, SEGMENT, SEGMENT), (3 * PAGE, PAGE, 0), (2 * PAGE, 4 * PAGE, 0),
              (9 * PAGE, PAGE, SEGMENT), (20 * PAGE, PAGE, 0)]
    good = [take(used, block, 1) for block in blocks] == [0, 15, 1, 7, 31, -1]
    good = good and [take(bytearray(8), (3 * PAGE, PAGE, line), 14) for line in (0, SEGMENT)] == [0, 2]
    pool = Pool(PAGE, 100, 0, 0, [])
    good = good and pool.give([('heap', SEGMENT + 1), ('packets', 5, 5)]) == ''
    good = good and (pool.heap, pool.used.count(0)) == (PAGE, 83)
    good = good and pool.give([('dma', (SEGMENT, SEGMENT, SEGMENT))] * 4 + [('reserve', 19)]) == ''
    good = good and pool.give([('dma', (SEGMENT, SEGMENT, SEGMENT))]) == 'pages'
    good = good and [Pool(PAGE, 8, 0, 0, []).give([step]) for step in
                     (('heap', PAGE), ('heap', SEGMENT), ('core', SEGMENT), ('packets', 2, 1), ('reserve', 9), ('reserve', 8),
                      ('timing', SOUND_LATE_MS), ('timing', SOUND_LATE_MS + 1), ('open', 2, 1), ('open', 1, 1))
                     ] == ['heap', 'heap', 'heap', 'grant', 'queue', '', 'timing', '', 'open', '']
    good = good and [Pool(PAGE, 20, 0, 0, []).give([step]) for step in
                     (('heap', SEGMENT), ('core', SEGMENT))] == ['', 'heap']
    # The engine's plans by hand: 48 kHz stereo at full speed, the same under
    # EHCI's 128 ms, 44.1 kHz in 180-byte packets, 96 kHz 24-bit, and 125 us.
    good = good and [sound_plan(*form) for form in
                     ((48000, 4, 196, 8, 32), (48000, 4, 196, 8, 32, 128), (44100, 4, 180, 8, 32),
                      (96000, 6, 582, 8, 32), (48000, 4, 28, 1, 32), (192000, 4, 100, 1, 32))
                     ] == [(16, 16000, 10, 19), (16, 16000, 8, 8), (16, 16000, 10, 21),
                           (16, 16000, 9, 9), (32, 4000, 32, 32), (32, 4000, 19, 19)]
    return good


def split(rt, kb):
    div, mul = rt['share']
    pool = kb * KB
    heap = (pool // div * mul) & ~(PAGE - 1)
    return heap, (pool - heap) // PAGE


# Rate, bytes a frame and the endpoint's packet: what a common device offers.
CD = (44100, 4, 180)
DVD = (48000, 4, 196)
STUDIO = (96000, 6, 582)
VOICE = (16000, 2, 32)
FAST = (48000, 8, 56)        # 24 bits in 32, stereo, every 125 us
FAST_STUDIO = (96000, 8, 104)
FAST_LARGE = (192000, 4, 100)


def combinations(model):
    # What runs together, and what the pin record (docs/testing/dos-pin.md)
    # says of it: the smallest pool that holds it, or why none does. Each
    # stream must open in turn with the whole queue asked. A row whose result
    # moves fails until the record follows.
    stick = [('heap', STICK_HEAP)] + [('dma', (PAGE, PAGE, 0))] * STICK_PAGES
    rows = []
    for name, form in (('44.1 kHz 16-bit', CD), ('48 kHz 16-bit', DVD), ('96 kHz 24-bit', STUDIO),
                       ('16 kHz mono', VOICE)):
        for kind in ('UHCI', 'OHCI', 'EHCI split', 'xHCI'):
            rows.append(('%s full-speed sound on %s, a stick' % (name, kind), kind.split()[0],
                         stick + model.sound(kind, form, pad=True),
                         3840))
    for name, form in (('48 kHz', FAST), ('96 kHz', FAST_STUDIO), ('192 kHz 16-bit', FAST_LARGE)):
        for kind in ('EHCI', 'xHCI'):
            rows.append(('%s 125 us sound on %s, a stick' % (name, kind), kind,
                         stick + model.sound(kind, form, 1, True),
                         'timing' if form == FAST_LARGE else 3840))
    split_sound = model.sound('EHCI split', DVD)
    fast = model.sound('EHCI', FAST_STUDIO, 1)
    return rows + [
        ('a 320 by 240 camera and a stick, on EHCI', 'EHCI', stick + model.camera(CAMERA_SMALL), 3840),
        ('a 640 by 480 Motion-JPEG camera and a stick, on EHCI', 'EHCI', stick + model.camera(CAMERA_JPEG), 5940),
        ('a 320 by 240 camera, then full-speed sound, on EHCI', 'EHCI',
         stick + model.camera(CAMERA_SMALL) + split_sound, 5280),
        ('a 320 by 240 camera, then 125 us sound, on EHCI', 'EHCI',
         stick + model.camera(CAMERA_SMALL) + fast, 5592),
        ('125 us sound, then a 320 by 240 camera, on EHCI', 'EHCI',
         stick + fast + model.camera(CAMERA_SMALL), 4152),
        ('a 320 by 240 camera on xHCI', 'xHCI', stick + model.camera(CAMERA_SMALL, 'xHCI', True), 3840),
        ('a 640 by 480 YUY2 camera alone on EHCI', 'EHCI', model.camera(CAMERA_LARGE), 'pages'),
        ('48 kHz sound on xHCI in the sizing configuration', '', model.sound('xHCI', DVD, pad=True), 4080),
    ]


WHY = {'heap': 'the heap is short', 'pages': 'the DMA pages are short', 'start': 'the start does not fit',
       'grant': "its queue is longer than the controller's grant",
       'timing': 'its queue is shorter than the service lateness allowed for',
       'queue': 'the usual queue of 128 packets, not the deep one',
       'open': "its transfer is larger than the controller takes whole"}


def main():
    ap = argparse.ArgumentParser(description='the pool split held to the host model')
    ap.add_argument('--repo', default=os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
    ap.add_argument('--core', required=True)
    ap.add_argument('--class', dest='classes', required=True)
    ap.add_argument('--wcl', required=True)
    ap.add_argument('--host', choices=('nt', 'linux'), required=True)
    ap.add_argument('--work', required=True)
    ap.add_argument('--queue-ms', type=int, help='another RdcUsbIsoQueueMs than the default, to report on: one that gives every modeled xHCI pipe more than setting zero')
    a = ap.parse_args()
    if a.queue_ms is not None and a.queue_ms < 1:
        ap.error('--queue-ms must be above 0')
    if not self_test():
        print('poolsplit: FAIL: the model breaks its own rules')
        return 1
    rt = runtime(a.repo)
    default_ms = Model.default_queue_ms(a.repo)
    model = Model(a.repo, a.core, a.classes, a.wcl, a.host, a.work, a.queue_ms)
    v = model.v
    blocks = model.dma_blocks()
    base_heap = model.heap_peak()
    worst = dma_worst(blocks)
    print('poolsplit: RdcUsbIsoQueueMs %d; one xHCI: %d bytes of state, a block of %d pages with 64 scratchpads, an event segment of %d pages'
          % (model.queue_ms, v['XHCI_CORE'], page_count(model.xhci_block), page_count(v['XHCI_EVENT_RING_ISO_BYTES'])))
    for kind, uframes, name in (('UHCI', 8, 'UHCI'), ('OHCI', 8, 'OHCI, 1 ms'), ('EHCI split', 8, 'EHCI, full speed'),
                                ('EHCI', 8, 'EHCI, high speed, 1 ms'), ('EHCI', 1, 'EHCI, high speed, 125 us'),
                                ('xHCI', 8, 'xHCI, 1 ms'), ('xHCI', 1, 'xHCI, 125 us')):
        ring, heap = model.ring(kind, uframes)
        held = model.reserve(kind, uframes)
        print('poolsplit: an isochronous pipe on %s: %d packets, %d pages, %d bytes of heap%s'
              % (name, model.grant(kind, uframes), dma_peak(ring), sum(heap),
                 ', %d more pages free at the open' % held[0][1] if held else ''))
    print('poolsplit: heap peak at the start (estimate) %d bytes' % base_heap)
    print('poolsplit: DMA peak at the start (estimate) %d pages, %d wherever the pool lies' % (dma_peak(blocks), worst))
    div, mul = rt['share']
    print('poolsplit: the driver: default %d KB, the loader %d KB, /POOL:n %d KB to %d KB, the heap %d/%d of the pool'
          % (rt['default'], rt['loader'], rt['least'], rt['most'], mul, div))
    bad = 0
    if not (rt['default'] == rt['loader'] and rt['least'] == rt['no_xhci'] <= rt['one_xhci'] <= rt['default']):
        print('poolsplit: FAIL: the default and the loader pool differ, or the smaller pools are not in order')
        bad += 1
    if rt['most'] != BUILD_MAX:
        print('poolsplit: FAIL: the most of /POOL:n differs from the shipped %d KB' % BUILD_MAX)
        bad += 1
    # The smaller pools are what the shell takes with no xHCI and with one.
    for what, kb, xhci in (('the default', rt['default'], XHCI_COUNT), ('the pool with no xHCI', rt['no_xhci'], 0),
                           ('the pool with one xHCI', rt['one_xhci'], 1), ('the most', rt['most'], XHCI_COUNT)):
        heap, count = split(rt, kb)
        blocks_here = model.dma_blocks(xhci)
        need_heap, worst_here = model.heap_peak(xhci), dma_worst(blocks_here)
        dma_ok = count >= worst_here and dma_fits_anywhere(blocks_here, count)
        print('poolsplit: %s, %d KB: heap %d KB, DMA %d pages -> heap %s, DMA %s'
              % (what, kb, heap // KB, count, 'fits' if heap >= need_heap else 'does not fit',
                 'fits, every block found wherever the pool lies' if dma_ok else 'short'))
        if heap < need_heap or not dma_ok:
            print('poolsplit: FAIL: required allocator budget does not fit')
            bad += 1
    for line in planner_shortfalls(a.repo, model):
        print('poolsplit: FAIL: ' + line)
        bad += 1
    starts = {}

    def start(kb, first, kind, base):
        # A pool with the PC's own blocks placed, made once for each kind.
        if (kb, first, kind) not in starts:
            heap, count = split(rt, kb)
            starts[kb, first, kind] = Pool(heap, count, first, *base)
        return starts[kb, first, kind].copy()
    for name, kind, steps, expect in combinations(model):
        # The readings of an xHCI predate the 64 KB event segment.
        base = ((READ_IDLE[kind][0], [(READ_IDLE[kind][1] * PAGE, PAGE, 0)]
                 + ([(v['XHCI_EVENT_RING_ISO_BYTES'], SEGMENT, SEGMENT)] if kind == 'xHCI' else []))
                if kind else (base_heap, blocks))

        def refusal(kb, every=False):
            # At every place of the DMA pages in a 64 KB window, and where
            # asked with the 2 GB line at every sixteenth page of them.
            heap, count = split(rt, kb)
            places = [0x1000 + at for at in range(SEGMENT // PAGE)]
            if every:
                places += [XHCI_BOUNDARY_LINE // PAGE - at for at in range(5, count, 16)]
            return next((why for why in (start(kb, first, kind, base).give(steps)
                                         for first in places) if why), '')
        # Every size in /POOL:n's own step of 4 KB, from the most down: the
        # result is the smallest from which every larger size fits, since a
        # smaller pool can place its blocks luckier than a larger one.
        fits = []
        # Sound and cameras run at the default pool at least (the smaller ones are
        # taken only with both left out), so a result is counted from there up.
        for kb in range(rt['most'], rt['default'] - 1, -4):
            if refusal(kb, True):
                break
            fits.insert(0, kb)
        found = fits[0] if fits else refusal(rt['most'], True)
        print('poolsplit: %s: %s' % (name, 'fits from %d KB' % found if fits else
              'does not fit at %d KB, %s' % (rt['most'], WHY[found])))
        # The record holds the default setting's results; another is reported.
        if model.queue_ms == default_ms and (found != expect or (fits and fits[0] > BUILD_MAX)):
            print('poolsplit: FAIL: the pin record says %s' % (
                'from %d KB' % expect if isinstance(expect, int) else WHY[expect]))
            bad += 1
    print('poolsplit: %d failures' % bad)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
