"""Run the bridge model on src/vxd/rdcuvbt.c and altered copies that it must reject.

Record 0054, section 9. Each alteration's text must occur exactly once. The copy
is written into its own folder, which comes first on the include path, so the
model's include of rdcuvbt.c takes the copy.
"""

import argparse
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]
VXD = ROOT / "src/vxd"
MODEL = Path(__file__).with_name("btmod.c")

# name: ((old, new), ...), a check of btmod.c that must fail
ALTERATIONS = {
    "keep-any-device": ((
        ("    if (!hci)\n        return 0;\n", ""),
    ), "a device that is no controller is declined"),
    "keep-without-a-client": ((
        ("    if (stopped() || !attached)\n        return 0;\n    for", "    if (stopped())\n        return 0;\n    for"),
    ), "no client: a controller is not kept"),
    "any-alternate": ((
        ("    if (d[3])                           /* alternate setting 0 */\n        return 0;\n", ""),
    ), "an alternate setting is not"),
    "claim-twice": ((
        ("        if (!d->held || d->claimed || d->closing)", "        if (!d->held || d->closing)"),
    ), "claimed once"),
    "isochronous-pipes": ((
        ("p[0] < 7 || (p[3] & 3) == 1", "p[0] < 7"),
    ), "an isochronous pipe is left out"),
    "short-is-fine": ((
        ("actual < r->len && !(r->flags & RDBT_F_SHORTOK)", "actual < r->len && !r->flags"),
    ), "short without SHORTOK"),
    "no-data-in": ((
        ("            if (s->x.in && actual)\n                copy(r->buf, s->x.buf, actual);\n", ""),
    ), "data copied"),
    "newest-waiting-first": ((
        ("(!s || d->slot[i].seq < s->seq)", "(!s || d->slot[i].seq > s->seq)"),
    ), "in order"),
    "overtake-the-queue": ((
        ("        if (i < nheld && !r->cancel && r->op == RDBT_OP_XFER)\n            continue;\n        if (!run(r)) {",
         "        if (!run(r)) {"),
        ("            if (nheld == sizeof(held) / sizeof(held[0]))\n                break;\n"
         "            held[nheld].func = r->func;\n            held[nheld++].pipe = r->pipe;\n", ""),
    ), "sent in the order queued"),
    "post-a-read": ((
        ("    if (!may && in) {", "    if (!may && in && len > RDBT_BIG) {"),
    ), "off the work stack an IN is refused"),
    "answer-before-the-end": ((
        ("    s->limit = wait_limit(timeout_ms);\n    return wait_for(s, buf, began, s->limit);",
         "    s->limit = wait_limit(timeout_ms);\n    flush(d, -1);\n    return (int)len;"),
    ), "it ended before the call returned"),
    "one-piece": ((
        ("    } while (done < len);", "    } while (0);"),
    ), "a long transfer in pieces"),
    "cancel-again": ((
        ("    else if (s->state == S_FLIGHT && !s->cancelled &&", "    else if (s->state == S_FLIGHT &&"),
    ), "the core was asked to cancel once"),
    "release-without-callbacks": ((
        ("        finish(r, RDBT_CANCEL);         /* it may detach: the rest are not owed */", "        ;"),
    ), "every request is back before release returns"),
    "release-keeps-the-handle": ((
        ("    d->claimed = 0;\n    ++d->gen;", "    d->claimed = 0;"),
    ), "claimed again with a new handle"),
    "kept-hides-the-release": ((
        ("    s->x.done = 1;                      /* a waiter stays marked, for a release */",
         "    s->x.done = 1;\n    s->sync = 0;"),
    ), "a kept transfer of a released claim answers gone"),
    "late-submit": ((
        ("    if (s->sync && ops_ms() - s->began >= s->limit)\n        return 0;", "    if (0)\n        return 0;"),
    ), "and never submitted"),
    "abort-waits-for-a-buffer": ((
        ("        if (i < nheld && !r->cancel && r->op == RDBT_OP_XFER)", "        if (i < nheld)"),
    ), "an abort passes a read waiting for a buffer"),
    "block-taken-again": ((
        ("        if (!d->bufs)\n            d->bufs = rdbt_host.buffers", "            d->bufs = rdbt_host.buffers"),
    ), "the same block again"),
    "release-goes-on-after-detach": ((
        ("    while (out && registration == mine) {", "    while (out) {"),
    ), "the rest are left alone"),
    "event-submits": ((
        ("    if (!may) {\n", "    if (!may) {\n        flush(d, -1);\n"),
    ), "the event submits nothing itself"),
    "close-failure-hidden": ((
        ("    if (rdbt_host.pipe_close(h) != RDBT_OK)\n        return RDBT_ERROR;\n    p->used = 0;",
         "    if (rdbt_host.pipe_close(h) != RDBT_OK)\n        return RDBT_OK;\n    p->used = 0;"),
    ), "the failed close is answered"),
    "gone-as-cancel": ((
        ("            if (!devs[s->dev].handle && status != RDBT_OK)\n                status = RDBT_GONE;\n", ""),
    ), "gone"),
    "callbacks-after-detach": ((
        ("    if (attached && !stopped() && client.done)", "    if (!stopped() && client.done)"),
    ), "detached: no callback"),
    "callbacks-while-stopping": ((
        ("    if (attached && !stopped() && client.done)", "    if (attached && client.done)"),
        ("    if (stopped())\n        return;\n    deliver();", "    deliver();"),
        ("    while (ring_count && !stopped()) {", "    while (ring_count) {"),
    ), "stopping: no callback"),
    "report-protocol": ((
        ("(kind != 1 && kind != 2) || rd)", "(kind != 1 && kind != 2) || (unsigned long)rd == 1234567UL)"),
    ), "no report protocol"),
    "rollover-taken": ((
        ("        if (now[i] == 1)                /* ErrorRollOver: keys unknown */\n            return;\n",
         "        ;\n"),
    ), "rollover changes nothing"),
    "no-repeat-delay": ((
        ("h->repeat_at = ops_ms() + 500;", "h->repeat_at = ops_ms();"),
    ), "no repeat before 500 ms"),
    "full-ring-drops": ((
        ("        h->over_len = (unsigned char)n;\n", ""),
    ), "a release behind a full ring"),
    "kept-slot-reused": ((
        ("    s->state = S_KEPT;                  /* the buffer and the transfer stay the core's */",
         "    s->state = S_FREE;"),
    ), "its buffer is not taken again"),
    "release-misses-the-operation": ((
        ("    if (working && of_func(working->func, 0) == d) {",
         "    if (working && of_func(working->func, 0) == d && !d) {"),
    ), "the request under way comes back with the release, once"),
    "sync-not-revoked": ((
        ("            s->revoked = 1;\n", ""),
    ), "the waiting call answers gone"),
    "open-after-release": ((
        ("        if (!still(d, gen)) {           /* recorded first", "        if (!still(d, gen) && !d) {           /* recorded first"),
    ), "no pipe is opened after the release"),
    "remove-without-release": ((
        ("            release_hid(h);\n",
         "            h->kind = 0;\n            if (!h)\n                release_hid(h);\n"),
    ), "removal releases"),
}


def build(args, work, source):
    work.mkdir(parents=True, exist_ok=True)
    exe = work / ("btmod.exe" if args.host == "nt" else "btmod")
    built = subprocess.run([str(args.wcl), "-q", "-bt=" + args.host, "-l=" + args.host, "-we", "-wx",
                            "-i=" + str(source.parent), "-i=" + str(VXD),
                            "-i=" + str(ROOT / "src/include"), "-fe=" + exe.name, str(MODEL)],
                           cwd=work, capture_output=True, text=True, timeout=60)
    if built.returncode:
        raise SystemExit(f"{work.name}: build failed: {built.stdout}{built.stderr}")
    try:
        return subprocess.run([str(exe)], cwd=work, capture_output=True, text=True, timeout=30)
    except subprocess.TimeoutExpired as error:
        raise SystemExit(f"{work.name}: the model did not end") from error


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wcl", type=Path, required=True)
    parser.add_argument("--host", required=True, choices=("nt", "linux"))
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    original = (VXD / "rdcuvbt.c").read_bytes().decode("ascii").replace("\r\n", "\n")
    base = args.work.resolve()
    result = build(args, base / "baseline", VXD / "rdcuvbt.c")
    if result.returncode:
        raise SystemExit(f"baseline: {result.stdout}{result.stderr}")
    print(result.stdout.strip(), flush=True)
    survivors = []
    for name, (edits, expected) in ALTERATIONS.items():
        data = original
        for old, new in edits:
            if data.count(old) != 1:
                raise SystemExit(f"{name}: {data.count(old)} matches for {old[:60]!r}")
            data = data.replace(old, new)
        work = base / name
        source = work / "copy" / "rdcuvbt.c"
        source.parent.mkdir(parents=True, exist_ok=True)
        source.write_bytes(data.encode("ascii"))
        try:
            result = build(args, work, source)
        except SystemExit as error:
            survivors.append(str(error)[-1500:])
            continue
        if result.returncode != 1 or f"FAIL {expected} (" not in result.stdout:
            survivors.append(f"{name}: expected '{expected}', got exit {result.returncode}: "
                             f"{result.stdout[-1500:]}{result.stderr}")
            continue
        print(f"{name} rejected: {expected}", flush=True)
        shutil.rmtree(work, ignore_errors=True)
    if survivors:
        raise SystemExit("\n".join(survivors))
    print(f"bridge model: {len(ALTERATIONS)} altered copies rejected")


if __name__ == "__main__":
    main()
