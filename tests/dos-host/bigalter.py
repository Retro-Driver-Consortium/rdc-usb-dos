#!/usr/bin/env python3
"""bigalter.py - altered copies of src/dos/rdcuos.c that poolmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0036, section 11.6).
Each alteration's text must occur exactly once in rdcuos.c so that a change
to the source cannot silently leave a copy testing the original code.

    python bigalter.py --src rdcuos.c --work DIR -- <the compile command>

In the compile command, {dir} is the copy's object folder, {src} its altered
source and {exe} its program. The compile command must allow warnings.
"""
import argparse
import os
import re
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import altpar  # noqa: E402

HEAP_FIRST = """    if (left >= size && left - size >= RDCU_BIG_KEEP) p = heap_take(size, 0);
    if (p != NULL) return p;

"""
FIND_SLOT = r"""    for (i = 0; i < RDCU_BIG_MAX; i++)
        if (big_blocks[i].lin == NULL) break;
"""
TAKE_PAGES = """    if (i < RDCU_BIG_MAX)
        p = dma_take(size, 4096, 0, &phys, 0);
"""
REFUSAL_PREFIX = '        rdcu_log("dos: class memory: neither the heap nor the pages had room for ");\n'
REFUSAL_SIZE = "        rdcu_logu(size);\n"
HEAP_LAST = """        p = heap_take(size, 0);
        if (p != NULL) return p;
"""
PAGES_KEEP = """    if (!dma_keeps_run((size + 4095) >> 12)) {
        p = heap_take(size, 0);
        if (p != NULL) return p;
    }
"""
REFUSAL = r"""    if (p == NULL) {
        p = heap_take(size, 0);
        if (p != NULL) return p;
        rdcu_log("dos: class memory: neither the heap nor the pages had room for ");
        rdcu_logu(size);
        rdcu_log(" bytes\n");
        return NULL;
    }
"""
RESET = """    for (i = 0; i < RDCU_BIG_MAX; i++) {
        big_blocks[i].lin = NULL;
        big_blocks[i].size = 0;
    }
    rdcu_os.big_pages = rdcu_os.big_pages_peak = 0;
"""
ALTERATIONS = [
    ("pages taken first for large blocks",
     HEAP_FIRST + FIND_SLOT + PAGES_KEEP + TAKE_PAGES + REFUSAL,
     FIND_SLOT + TAKE_PAGES + REFUSAL),
    ("a large block takes the small ones' share of the heap",
     "left - size >= RDCU_BIG_KEEP", "1"),
    ("a large block leaves one byte more than the share",
     "left - size >= RDCU_BIG_KEEP", "left - size > RDCU_BIG_KEEP"),
    ("the share is kept where the pages have no run",
     "    if (p == NULL) {\n" + HEAP_LAST, "    if (p == NULL) {\n"),
    ("a large block takes the last DMA pages", PAGES_KEEP, ""),
    ("a large block leaves a run one page shorter", "if (run >= RDCU_BIG_PAGES_KEEP) return 1;", "if (run + 1 >= RDCU_BIG_PAGES_KEEP) return 1;"),
    ("a large block wants a run one page longer left", "if (run >= RDCU_BIG_PAGES_KEEP) return 1;", "if (run > RDCU_BIG_PAGES_KEEP) return 1;"),
    ("a large block is taken from every run that holds it", "            n = dma_pages + 1;\n", ""),
    ("a large block counts pages, not a run", "if (run >= RDCU_BIG_PAGES_KEEP) return 1;",
     "if (dma_pages - rdcu_os.dma_used >= 32) return 1;"),
    ("a small block falls back to pages",
     "    if (size < RDCU_BIG_MIN) return rdcu_heap_alloc(size);",
     "    if (size == 0) return rdcu_heap_alloc(size);"),
    ("total free heap space blocks a page fallback",
     TAKE_PAGES, TAKE_PAGES.replace("i < RDCU_BIG_MAX",
                                   "i < RDCU_BIG_MAX && rdcu_os.heap_size - rdcu_os.heap_used < size")),
    ("the table is checked after taking pages",
     FIND_SLOT + PAGES_KEEP + TAKE_PAGES,
     "    p = dma_take(size, 4096, 0, &phys, 0);\n" + FIND_SLOT +
     "    if (i == RDCU_BIG_MAX) p = NULL;\n"),
    ("a full table takes and rolls back pages",
     TAKE_PAGES,
     "    p = dma_take(size, 4096, 0, &phys, 0);\n"
     "    if (i == RDCU_BIG_MAX) {\n"
     "        rdcu_dma_give(p, size);\n"
     "        p = NULL;\n"
     "    }\n"),
    ("a successful page fallback logs the class memory refusal",
     REFUSAL,
     REFUSAL + "    {\n" + REFUSAL_PREFIX + REFUSAL_SIZE +
     r'        rdcu_log(" bytes\n");' + "\n    }\n"),
    ("a successful page fallback logs the initial heap failure",
     HEAP_FIRST, HEAP_FIRST.replace("heap_take(size, 0)", "heap_take(size, 1)"),
     "a successful fragmented-heap fallback is quiet"),
    ("an invalid heap free loses its diagnostic",
     '        rdcu_log("dos: a free of what is not a block of the heap: ");',
     '        return;',
     "an invalid memory service free logged"),
    ("initialization leaves the table and counts intact", RESET, ""),
    ("the class fallback logs a DMA allocation failure",
     "        p = dma_take(size, 4096, 0, &phys, 0);",
     "        p = dma_take(size, 4096, 0, &phys, 1);"),
    ("a class allocation refusal always logs 65536 bytes",
     REFUSAL, REFUSAL.replace("rdcu_logu(size)", "rdcu_logu(65536UL)")),
    ("a class allocation refusal logs the size before the prefix",
     REFUSAL_PREFIX + REFUSAL_SIZE, REFUSAL_SIZE + REFUSAL_PREFIX),
    ("a full page table blocks a large heap allocation",
     HEAP_FIRST + FIND_SLOT + PAGES_KEEP + TAKE_PAGES + REFUSAL,
     FIND_SLOT + "    if (i < RDCU_BIG_MAX) {\n"
     "        p = heap_take(size, 0);\n        if (p != NULL) return p;\n    }\n" +
     TAKE_PAGES + REFUSAL.replace(HEAP_LAST, "")),
    ("a 70000-byte block is freed as 64 KB",
     "            rdcu_dma_give(p, big_blocks[i].size);",
     "            rdcu_dma_give(p, big_blocks[i].size == 70000 ? 65536UL : big_blocks[i].size);",
     "the whole 18-page run is reusable"),
    ("a freed page block's entry stays occupied",
     "            big_blocks[i].lin = NULL;",
     "            ;"),
    ("an unknown address is passed to the page allocator",
     '    rdcu_log("dos: a free of what is not a block of the heap or the pages: ");',
     '    rdcu_dma_give(p, 4096);\n'
     '    rdcu_log("dos: a free of what is not a block of the heap or the pages: ");'),
    ("page blocks in use are never decremented",
     "            rdcu_os.big_pages--;",
     "            ;"),
    ("the self-test's pattern is left over the heap's first block's size",
     "    if (heap_head_kept) *(struct hblk *)heap_lo = heap_head;",
     "    if (heap_head_kept) ((struct hblk *)heap_lo)->next = heap_head.next;",
     "the free list after the self-test's pattern"),
    ("the heap's header is not kept before the pattern",
     "    if (heap_head_kept) heap_head = *(struct hblk *)heap_lo;",
     "    ;",
     "the free list after the self-test's pattern"),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--src", required=True)
    altpar.add_arguments(ap)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("bigalter: no compile command")
    with open(a.src, encoding="ascii") as f:
        text = f.read()

    def one(item):
        n, (what, old, new, *expected) = item
        if text.count(old) != 1:
            print("bigalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcuos.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).replace("\n", "\r\n").encode("ascii"))
        exe = os.path.join(d, "poolmodel.exe" if os.name == "nt" else "poolmodel")
        c = [x.replace("{dir}", d).replace("{src}", src).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("bigalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln.strip() for ln in out.splitlines() if ln.strip().startswith("FAIL")]
        summary = re.search(r"^poolmodel: (\d+) sizes, (\d+) checks, ([1-9]\d*) failures\r?$",
                            out, re.MULTILINE)
        if r.returncode != 1 or not fails or summary is None:
            print("bigalter: %d (%s): expected failed checks, got exit %d:\n%s" %
                  (n, what, r.returncode, out))
            return 1
        if expected and not any(expected[0] in line for line in fails):
            print("bigalter: %d (%s): missing failed check %r:\n%s" % (n, what, expected[0], out))
            return 1
        print("bigalter: %d (%s): %s; first: %s" %
              (n, what, summary.group(0).strip(), fails[0]))
        return 0

    rcs = altpar.run_ordered(one, enumerate(ALTERATIONS, 1), altpar.jobs_from(a),
                             suite="bigalter", name=lambda item: item[1][0])
    if rcs is None:
        sys.exit(130)
    bad = sum(rcs)
    print("bigalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
