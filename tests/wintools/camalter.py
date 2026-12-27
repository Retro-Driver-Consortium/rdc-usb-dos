#!/usr/bin/env python3
"""camalter.py - altered copies of src/wintools/rdcucamc.c that tests/wintools/
camtest.c must fail.

Written new in rdc-usb-dos; test code (design record 0036, section 6; roadmap
Phase 9, task 9.2). Each alteration undoes one rule of the command line, a file
name, the end of a saved file, the DIB or AVI header, the colour conversion or the
preview's geometry; the copy is written into a folder of its own, camtest.c is
built with it and run, and it must fail. Each alteration's text must occur
exactly once in its file.

    python camalter.py --camc rdcucamc.c --work DIR -- <the compile command>

In the compile command, {camc} stands for the copy in the altered copy's folder,
{inc} for that folder and {exe} for the program to build.
"""
import argparse
import os
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import altpar  # noqa: E402

ALTERATIONS = [
    ("a wider picture gone down to",
     "        if (m[i].maxsize && m[i].w <= widest && cam_before(m, at, i)",
     "        if (m[i].maxsize && cam_before(m, at, i)"),
    ("the choice may be wider than asked",
     "        if (m[i].maxsize && m[i].w <= widest && (first",
     "        if (m[i].maxsize && (first"),
    ("the choice may be one the driver refuses",
     "        if (m[i].maxsize && m[i].w <= widest && (first",
     "        if (m[i].w <= widest && (first"),
    ("of two alike the last taken first",
     "    return a < b;",
     "    return a > b;"),
    ("the next mode may be one the driver refuses",
     "        if (m[i].maxsize && m[i].w <= widest && cam_before(m, at, i)",
     "        if (m[i].w <= widest && cam_before(m, at, i)"),
    ("the next mode the smallest, not the next",
     "(next < 0 || cam_before(m, i, next)))",
     "(next < 0 || cam_before(m, next, i)))"),
    ("the uncompressed format before MJPEG at one size",
     "    if (j != k) return j;",
     "    if (j != k) return k;"),
    ("a larger picture tried after a refusal",
     "    if (x != y) return x > y;",
     "    if (x != y) return x < y;"),
    ("a row's bytes not padded to four",
     "    return (unsigned)(((unsigned long)w * 3 + 3) & ~3UL);",
     "    return (unsigned)((unsigned long)w * 3);"),
    ("a word's bytes the wrong way round",
     "    p[0] = (unsigned char)v;\n    p[1] = (unsigned char)(v >> 8);",
     "    p[0] = (unsigned char)(v >> 8);\n    p[1] = (unsigned char)v;"),
    ("a double word's halves the wrong way round",
     "    cam_put16(p, (unsigned)v);\n    cam_put16(p + 2, (unsigned)(v >> 16));",
     "    cam_put16(p + 2, (unsigned)v);\n    cam_put16(p, (unsigned)(v >> 16));"),
    ("a file name's hundreds digit from the tens",
     "    num[0] = digits[n / 100 % 10];",
     "    num[0] = digits[n / 10 % 10];"),
    ("a file name's folder with no backslash",
     "    if (l && out[l - 1] != '\\\\' && out[l - 1] != ':' && l < size) out[l++] = '\\\\';",
     "    if (0) out[l++] = '\\\\';"),
    ("a drive root taken for a folder",
     "    if (l && out[l - 1] != '\\\\' && out[l - 1] != ':' && l < size) out[l++] = '\\\\';",
     "    if (l && out[l - 1] != '\\\\' && l < size) out[l++] = '\\\\';"),
    ("a file name's number past 999 not kept at 999",
     "    if (n < 0 || n > 999) n = 999;",
     "    if (n < 0 || n > 999) n = 0;"),
    ("a switch's letters not made upper case",
     "            if (n < (int)sizeof(w) - 1) w[n++] = *p >= 'a' && *p <= 'z' ? (char)(*p - 32) : *p;",
     "            if (n < (int)sizeof(w) - 1) w[n++] = *p;"),
    ("/REC with no number recording no seconds",
     "            if (rec) o->rec = v > 0 ? v : 10;",
     "            if (rec) o->rec = v;"),
    ("a number with characters joined to it taken",
     "            if (*p && *p != ' ' && *p != '\\t' && *p != '/') continue;",
     "            if (0) continue;"),
    ("a switch joined to a number not ending it",
     "            if (*p && *p != ' ' && *p != '\\t' && *p != '/') continue;",
     "            if (*p && *p != ' ' && *p != '\\t') continue;"),
    ("a tab before a number not passed",
     "            while (*p == ' ' || *p == '\\t') p++;",
     "            while (*p == ' ') p++;"),
    ("/MODE's number not taken",
     "            else o->mode = v;",
     "            else o->mode = 0;"),
    ("a DIB header's planes",
     "    cam_put16(b + 12, 1);",
     "    cam_put16(b + 12, 2);"),
    ("a DIB header's bits a pixel",
     "    cam_put16(b + 14, 24);",
     "    cam_put16(b + 14, 32);"),
    ("a DIB header's image bytes for a compressed frame the other way",
     "    cam_put32(b + 20, comp ? (unsigned long)w * h * 3 : "
     "(unsigned long)cam_stride(w) * (unsigned long)h);",
     "    cam_put32(b + 20, comp ? (unsigned long)cam_stride(w) * (unsigned long)h : "
     "(unsigned long)w * h * 3);"),
    ("an AVI's stream count",
     "    cam_put32(b + 56, 1);                                       /* streams */",
     "    cam_put32(b + 56, 2);                                       /* streams */"),
    ("an AVI's movi size without its four-character code",
     "    cam_put32(b + 216, 4 + a->bytes);",
     "    cam_put32(b + 216, a->bytes);"),
    ("an AVI's stream handlers exchanged",
     '    memcpy(b + 112, a->mjpg ? "MJPG" : "DIB ", 4);',
     '    memcpy(b + 112, a->mjpg ? "DIB " : "MJPG", 4);'),
    ("an AVI's rate",
     "    cam_put32(b + 132, 1000000UL);                              /* dwRate */",
     "    cam_put32(b + 132, 1000UL);                                 /* dwRate */"),
    ("an AVI's RIFF size without its index",
     "    cam_put32(b + 4, CAM_AVI_HDR - 8 + a->bytes + "
     "(a->frames ? 8 + a->frames * 16 : 8));",
     "    cam_put32(b + 4, CAM_AVI_HDR - 8 + a->bytes + a->frames * 16);"),
    ("the clamp's offset",
     "    return clampt[(v) + 384];",
     "    return clampt[(v) + 383];"),
    ("the dither's levels one fewer",
     "            int v = (i * 5 * 16 + bayer[k] * 255 / 1) / (255 * 16);",
     "            int v = (i * 4 * 16 + bayer[k] * 255 / 1) / (255 * 16);"),
    ("the dither's offsets not scaled",
     "    for (k = 0; k < 16; k++) cam_bayer4[k] = (signed char)((bayer[k] - 8) * 3);",
     "    for (k = 0; k < 16; k++) cam_bayer4[k] = (signed char)bayer[k];"),
    ("a YUY2 pixel's colour and brightness exchanged",
     "            u = py[1];\n            y1 = ytab[py[2]];\n            v = py[3];",
     "            u = py[3];\n            y1 = ytab[py[2]];\n            v = py[1];"),
    ("a pixel's green with the red term added",
     "        g = ugt[u] + vgt[v];",
     "        g = ugt[u] - vgt[v];"),
    ("a pixel's blue from the green table",
     "        b = ubt[u];",
     "        b = ugt[u];"),
    ("a strip past the bound taken as none",
     "    if (!spr) spr = 1;",
     "    if (!spr) spr = 2;"),
    ("a preview scaled up past three times",
     "    while (pk == 1 && w * (pf + 1) <= aw && h * (pf + 1) <= ah && pf < 4) pf++;",
     "    while (pk == 1 && w * (pf + 1) <= aw && h * (pf + 1) <= ah && pf < 3) pf++;"),
    ("a frame scaled down eight times at most",
     "    while ((w / pk > aw || h / pk > ah) && pk < 16) pk++;",
     "    while ((w / pk > aw || h / pk > ah) && pk < 8) pk++;"),
    ("a 16-colour row's bytes rounded down",
     "    stride = (unsigned)(((((long)(w / pk) * bpp + 7) / 8) + 3) & ~3L);",
     "    stride = (unsigned)(((((long)(w / pk) * bpp) / 8) + 3) & ~3L);"),
    ("a bounded text one byte past its buffer",
     "    if (t->n + 1 < t->size) t->p[t->n++] = c;",
     "    if (t->n < t->size) t->p[t->n++] = c;"),
    ("a bounded text's zero padding as nines",
     "    while (k < width && k < (int)sizeof(d) - 1) d[k++] = '0';",
     "    while (k < width && k < (int)sizeof(d) - 1) d[k++] = '9';"),
    ("a percent sign's second half not taken",
     "            fmt++;\n            cput(&t, '%');",
     "            cput(&t, '%');"),
    ("a preview with no window scaled down to nothing",
     "        l->pk = l->pf = 1;\n        l->pw = l->ph = 0;",
     "        l->pk = l->pf = 0;\n        l->pw = l->ph = 0;"),
    ("a save's failed close taken for success",
     "    if (fclose(f) != 0) err = 1;",
     "    fclose(f);"),
    ("a save's earlier error replaced by the stream's",
     "    if (ferror(f)) err = 1;",
     "    err = ferror(f) ? 1 : 0;"),
    ("a save's stream error not seen",
     "    if (ferror(f)) err = 1;",
     "    if (ferror(f)) err = 0;"),
    ("a raw frame's width limit past the row buffers",
     "    if (w < 1 || w > CAM_RAWW || h < 1 || h > CAM_RAWH) return 0;",
     "    if (w < 1 || w > 8192 || h < 1 || h > CAM_RAWH) return 0;"),
    ("a raw frame's height limit past a signed row counter",
     "    if (w < 1 || w > CAM_RAWW || h < 1 || h > CAM_RAWH) return 0;",
     "    if (w < 1 || w > CAM_RAWW || h < 1 || h > 32767L) return 0;"),
    ("an NV12 frame's odd sizes taken",
     "    if ((w & 1) || (!yuy2 && (h & 1))) return 0;   /* a pair of pixels shares its chroma */",
     "    if (0) return 0;"),
    ("a frame interval multiplied before it is divided",
     "    return ms / n * 1000UL + ms % n * 1000UL / n;",
     "    return ms * 1000UL / n;"),
    ("a frame interval's remainder dropped",
     "    return ms / n * 1000UL + ms % n * 1000UL / n;",
     "    return ms / n * 1000UL;"),
    ("a number that would wrap a 16-bit int taken as it wraps",
     "                v = v > (32767 - d) / 10 ? 32767 : v * 10 + d;     /* a 16-bit int stays whole */",
     "                v = v * 10 + d;"),
    ("a raw frame's short length taken",
     "    return need <= framelen;",
     "    return 1;"),
    ("an NV12 frame's size taken as a plane only",
     "    need = yuy2 ? need * 2UL : need * 3UL / 2UL;",
     "    need = yuy2 ? need * 2UL : need;"),
]



def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--camc", required=True)
    altpar.add_arguments(ap)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("camalter: no compile command")
    with open(a.camc, "rb") as f:
        source = f.read().decode("ascii").replace("\r\n", "\n")
    def one(item):
        n, (what, old, new) = item
        if source.count(old) != 1:
            print("camalter: %d (%s): its text occurs %d times in %s"
                  % (n, what, source.count(old), a.camc))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        camc = os.path.join(d, os.path.basename(a.camc))
        with open(camc, "wb") as f:
            f.write(source.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "camtest.exe" if os.name == "nt" else "camtest")
        c = [x.replace("{camc}", camc).replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("camalter: %d (%s): the build failed:\n%s"
                  % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode == 0:
            print("camalter: %d (%s): camtest passed the altered copy" % (n, what))
            return 1
        else:
            print("camalter: %d (%s): failed as it must, %s"
                  % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, enumerate(ALTERATIONS, 1), altpar.jobs_from(a),
                             suite="camalter", name=lambda item: item[1][0])
    if rcs is None:
        sys.exit(130)
    bad = sum(rcs)
    print("camalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
