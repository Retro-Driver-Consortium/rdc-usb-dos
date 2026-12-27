"""Build the RDCUXFER host test on single faults in copied tool logic."""
import argparse
import re
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import altpar

# Each copy must compile and fail a host assertion.
ALTERATIONS = [
    ("benchmark BUSY loses its quota detail", "result.status == RDCU_E_BUSY ? 6 : 0", "0"),
    ("hex prefix read as decimal", 'prefix(s, "0X")) {\r\n        s += 2;\r\n        radix = 16;',
     'prefix(s, "0X")) {\r\n        s += 2;\r\n        radix = 10;'),
    ("hex suffix read as decimal", "end--;\r\n        radix = 16;", "end--;\r\n        radix = 10;"),
    ("32-bit overflow wraps", " || n > (0xFFFFFFFFUL - digit) / radix", ""),
    ("case-sensitive switches", "upper(*s++) != *key++", "*s++ != *key++"),
    ("a second operation accepted", "if (have_op) return XF_USAGE;", "if (have_op && !*s) return XF_USAGE;"),
    ("controller id admitted", "n[0] >= RDCU_ID_HC", "n[0] > 0xFFFFUL"),
    ("EP0 admitted", " || !(n[1] & 0x0F)", ""),
    ("endpoint reserved bits admitted", " || (n[1] & 0x70)", ""),
    ("IN direction ignored", "(op == XF_IN || op == XF_QUEUE) && !(a->ep & 0x80)",
     "op == XF_QUEUE && !(a->ep & 0x80)"),
    ("OUT direction ignored", "op == XF_OUT && (a->ep & 0x80)", "op == XF_OUT && !a->ep"),
    ("queue depth nine allowed", "n[3] > XF_DEPTH", "n[3] > XF_DEPTH + 1"),
    ("queue count zero allowed", " || !n[4]", ""),
    ("full segment excluded", "n[2] > RDCU_USB_DATA_MAX", "n[2] >= RDCU_USB_DATA_MAX"),
    ("control OUT needs no file", "if (a->op == XF_CTRL && !(a->type & 0x80) && a->length && !file)",
     "if (a->op == XF_CTRL && !(a->type & 0x80) && a->length > 4096 && !file)"),
    ("short input sent", "status == XF_FILE_SIZE || *length != a->length", "status == XF_FILE_SIZE"),
    ("control type and request exchanged", "a->type | ((unsigned long)a->request << 8)",
     "a->request | ((unsigned long)a->type << 8)"),
    ("control timeout overwrites index", "a->index | (a->timeout << 16)", "a->timeout << 16"),
    ("nonzero OPEN lease", "ident.generation, 0, NULL, 0", "ident.generation, 60UL, NULL, 0"),
    ("stale generation sent", "ident.generation, 0, NULL, 0", "ident.generation - 1, 0, NULL, 0"),
    ("descriptor identity check skipped", "word(desc + 12) != ident.pid", "0"),
    ("owned devices listed", "ident.flags & RDCU_USB_IDENT_ELIGIBLE", "ident.flags"),
    ("unexpected enumeration nodes identified", "if (node->type != RDCU_UN_DEV) continue;",
     "if (!node->id) continue;"),
    ("public minor ignored", "if (r->io->version < RDCU_API_VERSION_09) goto version;",
     "if (!r->io->version) goto version;"),
    ("INFO minor ignored", "info.version < RDCU_API_VERSION_09", "!info.version"),
    ("large foreground copy disabled", "length > 512 ? RDCU_USB_POLL_LARGE : 0", "0"),
    ("pending completion treated as terminal", "} while (status == RDCU_E_PENDING);",
     "} while (status == RDCU_E_PENDING && !r->polled);"),
    ("poll repeated without waiting", "if (r->polled && !stopped(r)) r->io->wait(r->io->ctx);",
     "if (!r->polled && !stopped(r)) r->io->wait(r->io->ctx);"),
    ("newest ticket polled", "r->handle, r->ticket[r->head],",
     "r->handle, r->ticket[(r->head + r->used - 1) % XF_DEPTH],"),
    ("queue refills only when empty", "r->used < a->depth && r->used < a->count - collected",
     "r->used < a->depth && r->used < a->count - collected && (collected == 0 || !r->used)"),
    ("issued too many reads", "r->used < a->count - collected", "r->used < a->count"),
    ("queue total counts requested bytes", "total += r->req.retlen;", "total += a->length;"),
    ("benchmark terminal BUSY treated as success", "if (result.status) return error(r, result.status, result.status == RDCU_E_BUSY ? 6 : 0);",
     "if (result.status && result.status != RDCU_E_BUSY) return error(r, result.status, 0);"),
    ("bench totals omit failed result status", "if (result.status) return error(r, result.status, result.status == RDCU_E_BUSY ? 6 : 0);",
     "if (result.status == RDCU_E_BUSY) return error(r, result.status, 0);"),
    ("bench rate divides before scaling", "result.bytes_moved * 1000 / result.elapsed_ms",
     "result.bytes_moved / result.elapsed_ms * 1000"),
    ("hex high and low nibbles exchanged", "digits[byte >> 4]", "digits[byte & 15]"),
    ("no retry on AX-only BUSY", "r->req.status != XF_NO_REPLY && r->req.retlen != XF_CONTEXT_BUSY",
     "r->req.retlen != XF_CONTEXT_BUSY"),
    ("dropped BUSY detail", 'detail);\r\n        line(r, text);', '0UL);\r\n        line(r, text);'),
    ("no close after error", "if (r.handle) {", "if (r.handle && rc == XF_OK) {"),
    ("no close after success", "if (r.handle) {", "if (r.handle && rc != XF_OK) {"),
    ("abort ignored before next call", "memset(&r->req, 0, sizeof(r->req));\r\n        if (!cleanup && stopped(r))",
     "memset(&r->req, 0, sizeof(r->req));\r\n        if (!cleanup && !r->handle && stopped(r))"),
    ("outstanding tickets never cancelled", "if (cancelled) {", "if (cancelled && !r.used) {"),
    ("CLOSE uses ordinary retry budget", "fn == RDCU_FN_USB_CLOSE ? 90 : RC_TRIES", "RC_TRIES"),
    ("CLOSE warning suppressed after another error", "if (status != RDCU_E_OK && status != RDCU_E_NODEV) {",
     "if (rc == XF_OK && status != RDCU_E_OK && status != RDCU_E_NODEV) {"),
    ("CLOSE warning omits lease", "The handle lease is %u seconds.", "Try again later (%u)."),
    ("queue rejects a named destination", " && a->op != XF_QUEUE", ""),
    ("queue drops collected bytes", "        if (save_read(r, a, r->req.retlen) != XF_OK) return XF_FAILED;",
     "        if (a->op != XF_QUEUE && save_read(r, a, r->req.retlen) != XF_OK) return XF_FAILED;"),
    ("queue overwrites file", "length, a->op == XF_QUEUE);", "length, 0);"),
    ("failed output file reported as success", 'if (status != XF_FILE_OK) return file_error(r, "Cannot write',
     'if (status == XF_FILE_SIZE) return file_error(r, "Cannot write')
]


def dos_file_paths(source):
    """Check the DOS-only vector and append wiring around the fake file operations."""
    handler = re.search(r"static int __far critical_error\([^}]+}", source)
    main = source[source.index("int main("):]
    sequence = ("_dos_getvect(0x24)", "_harderr(critical_error)", "rc = xf_run(&a, &io)",
                "_dos_setvect(0x24, old_critical)")
    positions = [main.find(step) for step in sequence]
    return (handler is not None and "_hardresume(_HARDERR_FAIL);" in handler[0]
            and min(positions) >= 0 and positions == sorted(positions)
            and "append && lseek(h, 0L, SEEK_END) < 0" in source
            and "if (!append && (status != XF_FILE_OK || cancelled(NULL))) remove(path);" in source)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    altpar.add_arguments(ap)
    ap.add_argument("--src", type=Path, required=True)
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    args = ap.parse_args()
    cmd = args.cmd[1:] if args.cmd and args.cmd[0] == "--" else args.cmd
    if not cmd:
        ap.error("supply a compile command after --")
    dos = args.src.with_name("rdcuxfer.c").read_text(encoding="ascii")
    bad_dos = not dos_file_paths(dos)
    for old, new in (
        ("_harderr(critical_error);", ""),
        ("_hardresume(_HARDERR_FAIL);", "_hardresume(_HARDERR_ABORT);"),
        ("_dos_setvect(0x24, old_critical);", ""),
        ("lseek(h, 0L, SEEK_END)", "lseek(h, 0L, SEEK_SET)"),
    ):
        assert dos.count(old) == 1
        bad_dos += dos_file_paths(dos.replace(old, new))
    print("xfalter: DOS critical-error and append paths, %d failures across source and four copies" % bad_dos)
    original = args.src.read_bytes().decode("ascii")
    work = args.work.resolve()

    def one(item):
        num, (name, old, new) = item
        if original.count(old) != 1:
            print("xfalter: %02d (%s): expected one replacement site" % (num, name))
            return 1
        folder = work / ("a%02d" % num)
        folder.mkdir(parents=True, exist_ok=True)
        src = folder / args.src.name
        src.write_bytes(original.replace(old, new).encode("ascii"))
        exe = folder / ("xfertest.exe" if sys.platform == "win32" else "xfertest")
        command = [part.replace("{src}", str(src)).replace("{inc}", str(folder))
                   .replace("{exe}", str(exe)) for part in cmd]
        built = altpar.run(command, cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if built.returncode:
            print("xfalter: %02d (%s): build failed\n%s" %
                  (num, name, built.stdout.decode("ascii", "replace")))
            return 1
        result = altpar.run([str(exe)], cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        failure = next((s for s in result.stdout.decode("ascii", "replace").splitlines()
                        if s.startswith("FAIL ")), None)
        if result.returncode != 1 or not failure:
            print("xfalter: %02d (%s): no failed assertion (exit %d)" % (num, name, result.returncode))
            return 1
        print("xfalter: %02d (%s): %s" % (num, name, failure))
        return 0

    results = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(args))
    if results is None:
        return 130
    bad = sum(results)
    print("xfalter: %d altered copies, %d not failed as they must" % (len(results), bad))
    return int(bool(bad or bad_dos))


if __name__ == "__main__":
    sys.exit(main())
