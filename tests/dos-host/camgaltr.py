#!/usr/bin/env python3
"""Build and run altered copies of the camera glue. Each must fail a check."""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    ("name the largest pool in the largest pool", "s->glue->pool_kb < s->glue->pool_max_kb ? s->glue->pool_max_kb : 0",
     "s->glue->pool_max_kb"),
    ("name no pool in any pool", "s->glue->pool_kb < s->glue->pool_max_kb ? s->glue->pool_max_kb : 0", "0"),
    ("use the first free number", "if (!s) s = first;", "s = first;"),
    ("accept a short device list", "n > r->buflen / sizeof(*out)", "n - 1 > r->buflen / sizeof(*out)"),
    ("accept a short mode list", "s->dev.nmodes > r->buflen / sizeof(*out)",
     "s->dev.nmodes - 1 > r->buflen / sizeof(*out)"),
    ("accept timing equality", "queued - late - b.lead_us <= b.submit_us", "queued - late - b.lead_us < b.submit_us"),
    ("omit pipe lead", "queued - late - b.lead_us", "queued - late"),
    ("accept one transfer beyond the DOS cap", "p->Transfers > RDCU_CAM_XFER_MAX",
     "p->Transfers > RDCU_CAM_XFER_MAX + 1"),
    ("refuse the DOS cap itself", "p->Transfers > RDCU_CAM_XFER_MAX",
     "p->Transfers >= RDCU_CAM_XFER_MAX"),
    ("limit negotiated time to the class estimate", "negotiated ? b.queued_us : p->QueuedUs",
     "negotiated && b.queued_us < p->QueuedUs ? b.queued_us : p->QueuedUs"),
    ("allow a request larger than the pipe's packet grant",
     "if (negotiated && p->Packets > b.max_packets) return RDCUCL_E_NOBW;", ""),
    ("waive heap-only blocks", "if (!heap_take(&b, block->bytes))", "if (0)"),
    ("ignore the page-block table", "if (b->entries && pages_take", "if (pages_take"),
    ("ignore DMA alignment", "mask = align - 1;", "mask = CAM_PAGE - 1;"),
    ("ignore the DMA boundary", "if (boundary) {", "if (0) {"),
    ("skip negotiated admission", "return admit(s, p, 1);", "return RDCUCL_OK;"),
    ("skip the negotiated frame size", "if (!class_take(&b, p->FrameAlloc))",
     "if (!class_take(&b, p->FrameBytes))"),
    ("leave the old reader's hold alone", "got = s->glue->ops->read_frame",
     "if (!r->arg1) return RDCU_E_BUSY;\r\n    got = s->glue->ops->read_frame"),
    ("pass the header size as the continuation offset", "s->inst, r->arg1, buf + head",
     "s->inst, r->arg1 ? r->arg1 + 16 : 0, buf + head"),
    ("accept fewer buffers than the negotiated pipe reserved",
     "b.reserved_transfers && p->Transfers != b.reserved_transfers", "0"),
    ("ignore unread stream expiry", "now - s->last_read < 10000UL", "1"),
    ("expire a stream despite a waiting reader",
     "if (s->dev.active && s->glue->clock) s->last_read = s->glue->clock();", ""),
    ("report a busy stop as done", "s->stop_status = status(rc);", "s->stop_status = 0;"),
    ("ignore the real-mode buffer of a frame read", "ULONG room = real_mode_room(r->buf, r->buflen);",
     "ULONG room = r->buflen;"),
    ("read past the end of the segment", "ULONG room = 0x10000UL - (far_ptr & 0xFFFFUL);",
     "ULONG room = 0xFFFFFFFFUL;"),
    ("read past the first megabyte", "if (room > 0x100000UL - first) room = 0x100000UL - first;", ""),
    ("take a buffer that starts above the first megabyte", "if (first >= 0x100000UL) return 0;", ""),
    ("pass the core's default transfer limit", "cfg.XferMax = RDCU_CAM_XFER_MAX;", "cfg.XferMax = 0;"),
    ("leave the transfer limit unset", "    cfg.XferMax = RDCU_CAM_XFER_MAX;\r\n", ""),
    ("ask the core a longer queue", "cfg.QueueMs = queue_ms;", "cfg.QueueMs = queue_ms + 1;"),
    ("retry a refused stop on every pass", "if (stop_camera(s) != RDCU_E_OK) s->last_read = now;",
     "(void)stop_camera(s);"),
    ("skip the bus rate check", " || rate_short(p)) return", ") return"),
    ("check the rate of the estimate alone", "|| rate_short(p)) return", "|| (!negotiated && rate_short(p))) return"),
    ("check the rate of the camera's choice alone", "|| rate_short(p)) return", "|| (negotiated && rate_short(p))) return"),
    ("ignore the camera's payload", "p->Payload > p->PacketBytes ||", ""),
    ("accept a payload one byte past the packet", "p->Payload > p->PacketBytes ||",
     "p->Payload > p->PacketBytes + 1 ||"),
    ("refuse a rate that just fits", "return rdcu_cam_product_above(exact, service, rdcu_cam_image_bytes(p->PacketBytes), p->Interval);",
     "return !rdcu_cam_product_above(rdcu_cam_image_bytes(p->PacketBytes), p->Interval, exact, service);"),
    ("count YUY2 at 12 bits a pixel", "exact *= 2;", "exact += exact / 2;"),
    ("count NV12 at 16 bits a pixel", "exact += (exact + 1) / 2;", "exact *= 2;"),
    ("take a compressed frame's size as its rate", "    else return 0;\r\n    /* The core's", "    /* The core's"),
    ("ignore the endpoint interval",
     "    if (p->EpInterval >= 1 && p->EpInterval <= 16) service <<= p->EpInterval - 1;\r\n", ""),
    ("time full speed in microframes", "? 1250UL : 10000UL", "? 1250UL : 1250UL"),
    ("ignore the pages to be left free", "pages_left(b) >= count + spare", "pages_left(b) >= count"),
    ("want one page more left free", "pages_left(b) >= count + spare", "pages_left(b) > count + spare"),
    ("take one page of the controller core's", "    while (count--)\r\n", "    if (count--)\r\n"),
    ("drop the heap header", "need = (bytes + CAM_HEAP_HEADER + 15) & ~15UL;", "need = (bytes + 15) & ~15UL;"),
    ("let a small class buffer take pages", "if (bytes < CAM_CLASS_MIN) return heap_take(b, bytes);", ""),
    ("fill the heap with large blocks", "left - bytes >= RDCU_CAM_HEAP_KEEP", "1"),
    ("keep the heap's share where the pages are full", "    return heap_take(b, bytes);\r\n}\r\n\r\n/* What", "    return 0;\r\n}\r\n\r\n/* What"),
    ("leave the ring's heap out", "heap_take(b, RDCU_CAM_EHCI_HEADER + packets * 8)", "heap_take(b, 1)"),
    ("round the ring's pages down", "(packets + RDCU_CAM_EHCI_PAGE - 1) / RDCU_CAM_EHCI_PAGE", "packets / RDCU_CAM_EHCI_PAGE"),
    ("refuse the usual ring", "(!block->boundary ||\r\n                    !ring_take(&b, block->boundary, 0, s->glue->queues != NULL))",
     "(1)"),
    ("take the usual ring where it is too short", "!block->boundary ||\r\n                    !ring_take(&b, block->boundary, 0, s->glue->queues != NULL)",
     "!ring_take(&b, 128, 0, 0)"),
    ("list a batch past the usual ring", "p->Transfers * p->Packets > block->bytes) {", "0) {"),
    ("leave the usual ring's growth out", "packets == RDCU_CAM_EHCI_USUAL && !grown ?", "packets == RDCU_CAM_EHCI_USUAL ?"),
    ("charge the core's own pages", "packets == RDCU_CAM_EHCI_USUAL && !grown ? 0 :", ""),
    ("say the timing for a short pool", "if (b.pool_short || (negotiated", "if ((negotiated"),
    ("forget that the estimate found the pool short", "s->pool_short = rc == RDCUCL_E_NOMEM;", "s->pool_short = 0;"),
    ("blame the pool for any short grant", "s->pool_short = rc == RDCUCL_E_NOMEM;", "s->pool_short = 1;"),
    ("blame the pool for a short queue of the host's", " &&\r\n                                 b.max_packets < p->Transfers * p->Packets)", ")"),
    ("hold a start to the pool's estimate", "(no_room(rc) && frame_bytes)", "(rc == RDCUCL_E_NOBW && frame_bytes)"),
    ("hold a start to the plan's packet", "if (rc == RDCUCL_OK || rc == RDCUCL_E_NOBW) *frame_bytes", "if (rc == RDCUCL_OK) *frame_bytes"),
    ("name the timing for every refused start", "            log_refusal(s, core_rc);", "            if (core_rc == RDCUCL_E_PARAM) core_rc = RDCUCL_E_NOBW;\r\n            log_refusal(s, core_rc);"),
    ("hold a start to the timing's estimate", "(no_room(rc) && frame_bytes)", "(rc == RDCUCL_E_NOMEM && frame_bytes)"),
    ("start at the camera's own rate whatever the list shows", "if (preview(s, &in, &frame_bytes) == RDCUCL_OK) break;", "break;"),
    ("try no lower rate", "if (!no_room(core_rc) || k + 1 >= rates) break;", "break;"),
    ("list the camera's own rate for a lower one", "core_rc == RDCUCL_OK ? in.Interval :", "core_rc == RDCUCL_OK ? frame->Interval[0] :"),
    ("say too little memory for the timing", "    case RDCUCL_E_NOBW:         /* the log names the time or the grant */\r\n",
     "    case RDCUCL_E_NOBW: return RDCU_E_SMALL;\r\n"),
    ("list no size for a mode that states none", "frame->MaxFrameSize ? frame->MaxFrameSize : frame_bytes;", "frame->MaxFrameSize;"),
    ("let a large block take the last run", "if (!keeps_run(b, (bytes + CAM_PAGE - 1) / CAM_PAGE) && heap_take(b, bytes)) return 1;", ""),
    ("take a block from every run that holds it", "            count = CAM_ULONG_MAX;\r\n", ""),
    ("count pages for the run left", "if (run >= RDCU_CAM_PAGES_KEEP) return 1;", "if (pages_left(b) >= 32) return 1;"),
    ("leave the requests out", "(b.request_bytes && !heap_take(&b, b.request_bytes))", "0"),
    ("leave the packet lists out", "(b.list_bytes && !heap_take(&b, b.list_bytes))", "0"),
]

def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--src", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("camgaltr: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("camgaltr: %d (%s): its text occurs %d times in %s"
                  % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcucamg.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "camgmod.exe" if os.name == "nt" else "camgmod")
        c = [x.replace("{src}", src).replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("camgaltr: %d (%s): the build failed:\n%s"
                  % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode != 1 or not fails:
            print("camgaltr: %d (%s): camgmod did not report a failed check" % (n, what))
            print(out)
            return 1
        else:
            print("camgaltr: %d (%s): failed as it must, %s"
                  % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("camgaltr: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
