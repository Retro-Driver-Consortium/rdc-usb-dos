#!/usr/bin/env python3
"""Check that the DOS camera command tests reject altered copies of their subject."""
import argparse
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import altpar  # noqa: E402

# Each edit changes a single rule, and must result in a test assertion failure.
ALTERATIONS = [
    ("empty list treated as a refusal", "r != RDCU_E_NODEV) {\n        return r;",
     "r != RDCU_E_OK) {\n        return r;"),
    ("mode byte count ignored", "dword(buf + RDCU_CAMMODE_MAXSIZE)", "0"),
    ("first removed camera captured", "if (!cam[RDCU_CAMDEV_GONE])", "if (1)"),
    ("timeout a tick early", "++waits == 201", "++waits == 200"),
    ("timeout a tick late", "++waits == 201", "++waits == 202"),
    ("header counted in next offset", "f.off = f.left = 2;",
     "f.left = 2; f.off = f.left + RDCU_FRAME_BYTES;"),
    ("stop skipped after a failure",
     "*stop_status = io->call(io->ctx, RDCU_FN_CAM_STOP, id, 0, NULL, 0, &used);",
     "*stop_status = r == RDCU_E_OK ? io->call(io->ctx, RDCU_FN_CAM_STOP, id, 0, NULL, 0, &used) : r;"),
    ("break while waiting ignored before the next request",
     "int r, interrupted = f->io->interrupted(f->io->ctx);",
     "int r, interrupted = 0;"),
    ("write proceeds after cancellation",
     "int r = io->interrupted(io->ctx);\n    if (r) return r;\n    return io->write",
     "return io->write"),
    ("stop failure lost on capture error", "if (r == RDCU_E_OK) r = *stop_status;",
     "if (r == RDCU_E_OK) r = *stop_status; else *stop_status = RDCU_E_OK;"),
    ("stop busy retry skipped", "tries == RC_TRIES", "tries == 0"),
    ("temporary file left on failure", "if (r != RDCU_E_OK && io->temp[0] && remove_path(io, io->temp) && r != CT_RESTORE)",
     "if (0)"),
    ("delete succeeds despite a critical error",
     "(!r && !critical)", "!r"),
    ("a failed deletion probe is treated as absence",
     "io->destination(io->ctx, path) == 0", "io->destination(io->ctx, path) <= 0"),
    ("uncertain deletion path omitted",
     'confirm removal of camera file: %s\\n", path);\n    return CT_REMOVE;',
     'confirm removal of camera file\\n", path);\n    return CT_REMOVE;'),
    ("first rename error loses the backup path",
     "if (r == CT_UNCERTAIN) return CT_RESTORE;", "if (r == CT_UNCERTAIN) return CT_FILE;"),
    ("rollback skipped", "int restored = io->rename(io->ctx, backup, file);", "int restored = 0;"),
    ("ignored restore error trusted",
     "if (restored && (restored != CT_UNCERTAIN ||", "if (restored && restored != CT_UNCERTAIN && (restored != CT_UNCERTAIN ||"),
    ("restore accepted without verifying where the original is",
     "io->destination(io->ctx, file) != 1 ||", ""),
    ("restore accepted without verifying that the backup is gone",
     "io->destination(io->ctx, backup) != 0", "0"),
    ("failed backup probe treated as absence",
     "io->destination(io->ctx, backup) != 0", "io->destination(io->ctx, backup) > 0"),
    ("critical rename error masked by cancellation",
     "if (r == CT_UNCERTAIN) {", "if (r == CT_UNCERTAIN && io->interrupted(io->ctx) == CT_CANCEL) r = 0;\n    if (r == CT_UNCERTAIN) {"),
    ("uncertain final rename treated as an ordinary failure", "if (r == CT_UNCERTAIN) {",
     "if (0) { r = CT_UNCERTAIN;"),
    ("uncertain first publication reported as an ordinary failure",
     'fprintf(io->out, "Could not confirm publication of camera file: %s\\n", file);\n        return CT_UNCERTAIN;',
     "return CT_FILE;"),
    ("uncertain publication destination omitted",
     "confirm publication of camera file: %s", "confirm publication of camera file"),
    ("temporary file left after an ignored rename error",
     "if (!io->destination(io->ctx, io->temp)) io->temp[0] = 0;", "io->temp[0] = 0;"),
    ("failed restoration path omitted", "original camera file: %s", "original camera file"),
    ("INT 24h error lost", "state->occurred = 1;", "state->occurred = 0;"),
    ("oversized camera list accepted", "used > io->capacity || ", ""),
    ("partial camera accepted", " || used % RDCU_CAMDEV_BYTES", ""),
    ("oversized mode list accepted", "used > cap || ", ""),
    ("partial mode accepted", " || used % RDCU_CAMMODE_BYTES", ""),
    ("oversized frame piece accepted", " || *used > cap", ""),
    ("a write retry marks the capture failed",
     "state->occurred = 1;", "state->occurred = state->failed = 1;"),
    ("INT 24h always fails", "if (flags & CT_CRIT_FAIL_OK)", "if (1)"),
    ("INT 24h ignore disallowed", "if (flags & CT_CRIT_IGNORE_OK)", "if (0)"),
    ("INT 24h ignores retry permission", "(flags & CT_CRIT_RETRY_OK) && ", ""),
    ("INT 24h retry limit exceeded", "state->retries < CT_CRIT_RETRIES", "state->retries <= CT_CRIT_RETRIES"),
    ("INT 24h falls back to the old direct-return action",
     "*/\n    return CT_CRIT_FAIL;", "*/\n    return 4;"),
    ("unoffered mode not described",
     "return r == RDCU_E_SMALL || r == RDCU_E_UNSUPPORTED ? CT_MODE : r;", "return r;"),
    ("mode refused for timing not described",
     "r == RDCU_E_SMALL || r == RDCU_E_UNSUPPORTED ?", "r == RDCU_E_SMALL ?"),
    ("NV12 rows require spare call buffer space",
     "if (cap < 2 * w + stride", "if (cap <= 2 * w + stride"),
    ("BMP row written at its top-down position", "(unsigned long)(h - 1 - y) * stride",
     "(unsigned long)y * stride"),
    ("first NV12 UV row reused", "y_end + (unsigned long)(y / 2) * w", "y_end"),
    ("BMP padding omitted", "write_piece(io, row, stride)", "write_piece(io, row, row_bytes)"),
    ("JPEG SOI ignored", "size < 4 || f->piece[0] != 0xFF || f->piece[1] != 0xD8", "size < 4"),
    ("JPEG EOI ignored", "prev == 0xFF && last == 0xD9 ? RDCU_E_OK : CT_FRAME",
     "RDCU_E_OK"),
]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    altpar.add_arguments(parser)
    parser.add_argument("--src", required=True, type=Path)
    parser.add_argument("--work", required=True, type=Path)
    parser.add_argument("cmd", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    cmd = args.cmd[1:] if args.cmd and args.cmd[0] == "--" else args.cmd
    if not cmd:
        parser.error("a compile command is required")
    work = args.work.resolve()
    original = args.src.read_bytes().decode("ascii")
    if "\r\n" in original:
        original = original.replace("\r\n", "\n")
        eol = "\r\n"
    else:
        eol = "\n"

    def one(item):
        n, (label, old, new) = item
        if original.count(old) != 1:
            print(f"camtalter: {n} ({label}): expected exactly one edit site")
            return 1
        folder = work / f"a{n:02d}"
        folder.mkdir(parents=True, exist_ok=True)
        src = folder / args.src.name
        exe = folder / ("camttest.exe" if os.name == "nt" else "camttest")
        src.write_bytes(original.replace(old, new).replace("\n", eol).encode("ascii"))
        command = [part.replace("{src}", str(src)).replace("{inc}", str(folder))
                   .replace("{exe}", str(exe)) for part in cmd]
        built = altpar.run(command, cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if built.returncode:
            print(f"camtalter: {n} ({label}): build failed\n{built.stdout.decode('ascii', 'replace')}")
            return 1
        result = altpar.run([str(exe), str(folder / "frame.jpg")], cwd=folder,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        failure = next((line for line in result.stdout.decode("ascii", "replace").splitlines()
                        if line.startswith("FAIL ")), "")
        if result.returncode != 1 or not failure:
            print(f"camtalter: {n} ({label}): expected an assertion failure, exit {result.returncode}")
            return 1
        print(f"camtalter: {n} ({label}): failed as required, {failure}")
        return 0

    results = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(args))
    if results is None:
        return 130
    print(f"camtalter: {len(results)} altered copies, {sum(results)} unexpected results")
    return int(any(results))


if __name__ == "__main__":
    sys.exit(main())
