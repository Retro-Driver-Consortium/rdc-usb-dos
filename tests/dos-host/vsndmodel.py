#!/usr/bin/env python3
"""Run the model of the enhanced mode sound part and require each altered copy to fail."""
import argparse
import re
import subprocess
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--class", dest="classes", type=Path, required=True)
    parser.add_argument("--target", choices=("nt", "linux"), default="nt")
    args = parser.parse_args()
    here = Path(__file__).resolve().parent
    root = here.parent.parent
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    audio = args.classes.resolve() / "src/class/audio"
    part = (root / "src/win386/rdcuvsnd.c").read_text(encoding="ascii")
    variants = (
        ("normal", "", ""),
        ("core version unchecked", "core->abi != RDCU_VPART_ABI", "0"),
        ("core size unchecked", "core->size < sizeof(*core) ||", ""),
        ("no handle owner", " || rings[i].vm != c->vm", ""),
        ("no handle check", "|| r->arg0 != rings[i].handle", ""),
        ("cursor unchecked", "(wr % size) % frame != 0 || ", ""),
        ("length past the segment", "r->buflen > 0x10000UL - (r->buf & 0xFFFF)", "0"),
        ("size past the locked ring", "size > pending.bytes - RDCU_RING_BYTES", "0"),
        ("mapped before the overlap check", "start - first < RDCU_RING_BYTES + rings[i].size", "0"),
        ("overlap unchecked", "first - start < RDCU_RING_BYTES + size", "0"),
        ("overlap across machines", "rings[i].vm == c->vm && start >= first", "start >= first"),
        ("close keeps the mapping", "    host->unmap(s->p, s->bytes);\n", ""),
        ("box stream kept", "rings[i].vm == vm) ring_end", "rings[i].vm == ~vm) ring_end"),
        ("changed size kept", "r->size == s->size && ", ""),
        ("block not watched", "if (s->mcb[i] != s->block[i]) return 0;", ";"),
        ("freed block written", "!block_kept(&rings[i])) ring_end(i, 0);", "!block_kept(&rings[i])) ring_end(i, 1);"),
        ("a taken ring used", "!host->mapped(s->p) || !block_kept(s)", "!block_kept(s)"),
        ("a taken ring marked at its end", "gone && host->mapped(rings[i].p) && ", "gone && "),
        ("MIDI input shared", "midi_owner[dev] && midi_owner[dev] != c->vm", "0"),
        ("MIDI input kept past its machine", "if (midi_owner[i] == vm) {", "if (midi_owner[i] == ~vm) {"),
        ("late close taken for this one", "if (!named) return RDCU_E_OK;", ";"),
        ("one number for every open", "*midi_place(dev, 0) = midi_opens;", "*midi_place(dev, 0) = 1;"),
        ("gone device keeps its owner", "status == RDCU_E_NODEV) midi_owner[dev] = 0;", "0) midi_owner[dev] = 0;"),
        ("first close gives up a shared input", "if (held > 1) {", "if (held > 8) {"),
        ("a closed number stays held", "            *named = 0;\n", "\n"),
        ("earlier holding kept", "for (i = 0; i < MIDI_OPENS; i++) midi_held[dev][i] = 0;", ";"),
        ("open past the places", " && !midi_place(dev, 0)) return RDCU_E_BUSY;", " && 0) return RDCU_E_BUSY;"),
        ("block without its mark written", "get32(b + WCB_BRIDGE) == WINBR_MAGIC ?", "1 ?"),
        ("DOS address taken for a ring", "lin < VMM_SHARED || size", "size"),
        ("ring remembered past the stop", "    bridge_forget();\n    rdcu_vsnd_release();", "    rdcu_vsnd_release();"),
        ("ring remembered past a fatal exit", "    bridge_forget();\n    running = 0;\n", "    running = 0;\n"),
        ("output published past a fatal exit", "        b[BRIDGE_OUTS] = 0;\n", ""),
        ("no bridge", "bridge_peer, bridge_ring, bridge_publish\n", "0, 0, 0\n"),
        ("fatal stop detaches", "if (!fatal) rdcu_vsnd_unbind();", "rdcu_vsnd_unbind();"),
        ("a refused block of pages passed over", "    if (!mem) {", "    if (0) {"),
        ("a refused block of pages asked again", "        no_pages = 1;\n", ""),
        ("idle not told", "if (idle) rdcu_vsnd_open_idle", "if (!idle) rdcu_vsnd_open_idle"),
    )
    includes = [f"-I{root / 'src/include'}", f"-I{root / 'src/common'}",
                f"-I{root / 'src/win386'}", f"-I{audio}"]
    for name, old, new in variants:
        if old and part.count(old) != 1:
            print(name, "the text to alter is not there once")
            return 1
        source = work / "rdcuvsnd.c"
        source.write_text(part.replace(old, new) if old else part, encoding="ascii")
        exe = work / "vsndmodel.exe"
        header = (root / "src/win386/rdcuvsnc.h").read_text(encoding="ascii")
        paged, slots = (int(re.search(rf"^#define RDCU_VSND_{name} (\d+)", header, re.M)[1]) for name in ("PAGED_KB", "SLOTS_BYTES"))
        pages_most = paged * 1024 - slots
        exe.unlink(missing_ok=True)
        subprocess.run([
            "wcl386", "-q", f"-bt={args.target}", f"-l={args.target}", "-wx",
            "-we" if not old else "-w0", "-DRDCU_DOS_AUDIO", "-DRDCU_API_SOUND_ONLY", f"-DVSND_PAGES_MOST={pages_most}",
            "-DRDCU_API_V09=1", "-DVMM_SHARED=0x1000UL", *includes, f"-fe={exe}", str(here / "vsndmodel.c"), str(source),
            str(root / "src/common/rdcuapi.c"), str(root / "src/win386/rdcuvaen.c"), str(root / "src/win386/rdcuvasy.c"),
        ], cwd=work, check=True)
        result = subprocess.run([str(exe)], cwd=work, capture_output=True, text=True, timeout=60)
        if (result.returncode == 0) == bool(old):
            print(name, result.returncode, result.stdout, result.stderr)
            return 1
        print(name, result.returncode, result.stdout.strip().splitlines()[0] if result.stdout else "")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
