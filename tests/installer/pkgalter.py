#!/usr/bin/env python3
"""pkgalter.py - altered copies of src/installer/rdcupkg.c that tests/installer/pkgtest.c must fail.

Written new in rdc-usb-dos; test code (design record 0048, sections 10.4 and 10.5).
Each alteration undoes one rule of how Setup reads the download's release set and the
other rdc packages: the strict reading of RDCUDIST.TXT (its count, its CRC-32, its
folders, the 8.3 names, the order), a file held to its entry, the identity after the
DOS driver's stamp, the images held to it, an image's module name, and the owner files.
The copy is built with pkgtest.c and run; it must end with exit 1 and the named check
failed: a crash, or another check alone, is no refusal. Each alteration's text must
occur exactly once in the file.

    python pkgalter.py --src FILE --fixtures WORK --work DIR [--jobs N] -- <the compile command>

--src is src/installer/rdcupkg.c; --fixtures is the work folder pkgtest is given (each
copy gets a folder of its own below --work). In the compile command, {src} stands for the
altered copy and {exe} for the program to build; a copy that does not build fails the
suite.
"""
import argparse
import os
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import altpar  # noqa: E402

ALTERATIONS = [
    ("Setup run from the installation folder brings no image",
     "        return pkg_admitted(name) && img[0] && stricmp(img, dir);",
     "        return pkg_admitted(name) && img[0] && stricmp(img, dir) && stricmp(src, dir);",
     "Setup run from the installation folder copies only the images from WIN1-3"),
    ("an image copied on itself",
     "        return pkg_admitted(name) && img[0] && stricmp(img, dir);",
     "        return pkg_admitted(name) && img[0] != 0;",
     "an image beside Setup there is not copied on itself"),
    ("the count of the END line not compared",
     "if (count != (unsigned long)n || crc != want || n == 0)",
     "if (crc != want || n == 0)",
     "a count that disagrees is refused, the list left empty"),
    ("the CRC-32 of the END line not compared",
     "if (count != (unsigned long)n || crc != want || n == 0)",
     "if (count != (unsigned long)n || n == 0)",
     "a CRC-32 that disagrees is refused"),
    ("an empty list taken",
     "if (count != (unsigned long)n || crc != want || n == 0)",
     "if (count != (unsigned long)n || crc != want)",
     "an empty list is refused"),
    ("a byte after END taken",
     "hex8(&p, end, &want) || lit(&p, end, \"\\r\\n\") || p != end)",
     "hex8(&p, end, &want) || lit(&p, end, \"\\r\\n\"))",
     "a byte after END is refused"),
    ("the format version not read",
     "if (lit(&p, end, \"RDCUDIST 1 \"))",
     "if (lit(&p, end, \"RDCUDIST \") || (p += 2, 0))",
     "another format version is refused"),
    ("small letters taken in a name",
     "} else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') {",
     "} else if (isalnum((unsigned char)c) || c == '-' || c == '_') {",
     "a name in small letters is refused"),
    ("a base name of nine taken",
     "} else if (++base > 8)",
     "} else if (++base > 9)",
     "a name longer than eight is refused"),
    ("small hex digits taken",
     "        else if (*s >= 'A' && *s <= 'F')\n            n = (n << 4) | (unsigned long)(*s - 'A' + 10);",
     "        else if ((*s | 0x20) >= 'a' && (*s | 0x20) <= 'f')\n            n = (n << 4) | (unsigned long)((*s | 0x20) - 'a' + 10);",
     "a CRC-32 in small letters is refused"),
    ("a leading zero taken",
     "(*s == '0' && s + 1 < end && isdigit((unsigned char)s[1]))",
     "0",
     "a size with a leading zero is refused"),
    ("names out of order taken",
     "(q->folder == e->folder && strcmp(q->name, e->name) >= 0))",
     "(q->folder == e->folder && strcmp(q->name, e->name) > 0))",
     "a name given twice is refused"),
    ("WIN1-3 before DOS taken",
     "if (q->folder > e->folder ||",
     "if (0 ||",
     "WIN1-3 before DOS is refused"),
    ("an entry found in another folder",
     "if (d->e[i].folder == folder && !stricmp(d->e[i].name, name))",
     "if (!stricmp(d->e[i].name, name))",
     "an entry is found only in its own folder"),
    ("a file's size not compared",
     "return size == e->size && (c ^ 0xFFFFFFFFUL) == e->crc ? 0 : 1;",
     "return (c ^ 0xFFFFFFFFUL) == e->crc ? 0 : 1;",
     "a size that differs does not match"),
    ("a file's CRC-32 not compared",
     "return size == e->size && (c ^ 0xFFFFFFFFUL) == e->crc ? 0 : 1;",
     "return size == e->size ? 0 : 1;",
     "a CRC-32 that differs does not match"),
    ("a pattern across a piece's edge not seen",
     "keep = n < (size_t)m - 1 ? n : (size_t)m - 1;",
     "keep = 0;",
     "the identity after the stamp is read, the stamp across a piece's edge"),
    ("a stamp there twice taken",
     "if (r != 1 || fseek(f, at, SEEK_SET) || fread(id, 1, PKG_ID_LEN, f) != PKG_ID_LEN)",
     "if (r < 1 || fseek(f, at, SEEK_SET) || fread(id, 1, PKG_ID_LEN, f) != PKG_ID_LEN)",
     "a stamp there twice is refused"),
    ("an identity cut short taken",
     "if (r != 1 || fseek(f, at, SEEK_SET) || fread(id, 1, PKG_ID_LEN, f) != PKG_ID_LEN)",
     "if (r != 1 || fseek(f, at, SEEK_SET) || fread(id, 1, PKG_ID_LEN, f) == 0)",
     "an identity cut short is refused"),
    ("the package ID twice in an image taken",
     "return a == 1 && b == 1 ? 0 : 1;",
     "return a >= 1 && b == 1 ? 0 : 1;",
     "an image with the package ID twice does not match"),
    ("the contract not held",
     "    memcpy(pins + 40, id, 4);\n    a =",
     "    memcpy(pins + 40, id, 0);\n    a =",
     "an image with the shell's package ID, pins and contract matches"),
    ("an NE image taken for LE",
     "fread(sig, 1, 4, f) != 4 || memcmp(sig, \"LE\\0\\0\", 4))",
     "fread(sig, 1, 4, f) != 4 || memcmp(sig + 1, \"E\\0\\0\", 3))",
     "an image that is not LE is refused"),
    ("a module name too long for the buffer taken",
     "(n = fgetc(f)) == EOF || n == 0 || n >= max)",
     "(n = fgetc(f)) == EOF || n == 0 || n > 15)",
     "a name longer than the buffer is refused"),
    ("the padding of a module name kept",
     "    for (i = n - 1; i >= 0 && out[i] == ' '; i--)\n        out[i] = 0;",
     "",
     "the module name RDCUENH is read"),
    ("a version of three numbers taken",
     "for (i = 0; i < 4; i++) {\n            if (dec(&q, qe, &part) || part > 65535UL || (i < 3 &&",
     "for (i = 0; i < 3; i++) {\n            if (dec(&q, qe, &part) || part > 65535UL || (i < 2 &&",
     "a good list is read"),
    ("bytes after the fourth number taken",
     "        if (q != qe)\n            goto bad;",
     "",
     "a version of five numbers is refused"),
    ("a NUL inside a module name taken",
     "    for (n = i + 1, i = 0; i < n; i++)",
     "    for (n = (int)strlen(out), i = 0; i < n; i++)",
     "a module name with a NUL inside is refused"),
    ("winhid's owner not required",
     "owner = !stricmp(v, \"rdchid\");",
     "owner = 1;",
     "a section of another owner claims nothing"),
    ("winhid's claim taken outside a section",
     "        if (!in)\n            continue;",
     "        in = 1;",
     "keys outside a section claim nothing"),
    ("the platform's directory compared by its beginning",
     "if (strlen(line + 2) == n && !strnicmp(line + 2, windir, n))",
     "if (!strnicmp(line + 2, windir, n))",
     "a directory that only begins the same is not listed"),
    ("the platform's kind not compared",
     "if (line[0] != (char)('0' + kind) || line[1] != ' ')",
     "if (line[1] != ' ')",
     "another kind is not listed"),
    # section 10.4: the selector of a driver line
    ("a selector in the comment taken",
     "    if (!*s || *s == ';')\n        return 0;\n    n = 1",
     "    if (!*s)\n        return 0;\n    n = 1",
     "a selector in the comment is none"),
    ("a selector of 0 taken as selecting an image",
     "if (on && !(n == 9 && w[8] == '0'))",
     "if (on)",
     "a selector of 0 selects no image"),
    ("a switch matched by its beginning",
     "    return key[k - 1] == ':' || n == k + 1;",
     "    return 1;",
     "only the switches themselves count"),
    ("the selector left in the switches",
     "        if (sw_is(w, n, \"WINVXD:\"))\n            continue;\n        memmove(out, before",
     "        memmove(out, before",
     "the selectors are taken out of the switches, the comment kept"),
    # section 10.4: the sources
    ("an image in the installation folder not making the images needed",
     "            need |= 4;",
     "            need |= 0;",
     "download: an image already in the installation folder makes them needed"),
    ("the download's images taken where none is needed",
     "    if (need && (PKG_HAS_ENH || PKG_HAS_W30)) {",
     "    if (1) {",
     "download: a run that needs no image checks the DOS files alone and copies none"),
    ("the download's DOS files not held to the list",
     "        if (d->e[i].folder == DIST_DOS && !own_settings(src, d->e[i].name))\n            bad |=",
     "        if (0)\n            bad |=",
     "download: a DOS file of the list missing is named and refused"),
    ("the settings file of an installation held to the list",
     " && !own_settings(src, d->e[i].name))",
     ")",
     "download: the settings file of an installation in Setup's own folder is the user's"),
    ("the settings file never held to the list",
     "           pjoin(path, src, \"RDCUINS.INI\") && there(path);",
     "           1;",
     "download: a settings file that differs from the list is refused"),
    ("an image that differs from the list taken",
     "                bad |= listed(out, &said, path, dist_find(d, DIST_WIN13, image_name(i)));",
     "                listed(out, &said, path, dist_find(d, DIST_WIN13, image_name(i)));",
     "download: an image that differs from the list is named and refused"),
    ("a missing WIN1-3 folder not named",
     "        if (!n) {\n            if (!said)",
     "        if (0) {\n            if (!said)",
     "download: a missing WIN1-3 folder is named, with the advice, and refused"),
    ("the sibling looked for inside Setup's folder",
     "    return pjoin(out, d, \"WIN1-3\") ? 0 : -1;",
     "    return pjoin(out, src, \"WIN1-3\") ? 0 : -1;",
     "download: a Windows 3.x selected takes the images from WIN1-3 beside DOS"),
    ("a damaged list not read strictly",
     "    if (n > DIST_BYTES || dist_parse(buf, n, d)) {",
     "    if (n > DIST_BYTES) {",
     "download: a damaged list is refused"),
    ("no images and an effective selector not refused",
     "        } else if (need & PKG_NEED_SEL) {",
     "        } else if (0) {",
     "other layout: no images and an effective selector are refused"),
    ("no images gone on with no warning",
     "            r = PKG_WARNED;",
     "            r = 0;",
     "other layout: no images and no selector go on with the warning"),
    ("the images left in the installation folder not held to the shell",
     ": pjoin(had, dir, image_name(i)) && there(had)))",
     ": 0))",
     "other layout: an older image left in the installation folder is refused beside the new shell"),
    ("a swapped set taken",
     "else if (pkg_image_module(f, m, sizeof(m)) || strcmp(m, modules[k & 1]))",
     "else if (pkg_image_module(f, m, sizeof(m)))",
     "download: a swapped set is refused"),
    ("a mixed set taken",
     "    else if (!id || pkg_image_matches(f, id))",
     "    else if (!id)",
     "download: a mixed set is refused"),
    ("a shell without its identity taken",
     "            if (!have_id) {",
     "            if (0) {",
     "download: a shell without its identity is refused beside the images"),
    ("only one image name known",
     "    return !stricmp(name, PKG_IMG_ENH) || !stricmp(name, PKG_IMG_W30) ||",
     "    return !stricmp(name, PKG_IMG_ENH) ||",
     "Setup run from the installation folder copies only the images from WIN1-3"),
    # section 10.5: the other packages
    ("rdc-winhid's version not read",
     "            if (pkg_rdchown_claims(text, \"RDCHDRV.SYS\", ver, sizeof(ver)) != 1)",
     "            if (1)",
     "the other packages named, with the owner file's version or version unknown"),
    # section 10.6: the memory figure
    ("the core's XMS not rounded up to 4 KB",
     "(end + 0x4000UL + 4095UL) / 4096UL * 4096UL",
     "(end + 0x4000UL)",
     "the core image's XMS rounded up to 4 KB"),
    ("a core end past its bound taken",
     "if (rd32(f, 12L, &end) || end - 0x80004000UL > 0x00FFFFFFUL)",
     "if (rd32(f, 12L, &end))",
     "an end below the image's base is refused"),
    ("/WIN not first",
     "    if (f_win)\n        return res_noser;\n",
     "",
     "/WIN keeps no serial area and no interrupt part"),
    ("/NOSER before /IRQ",
     "    if (f_irq)\n        return res_irq;\n    return f_noser ? res_noser : res_def;",
     "    if (f_noser)\n        return res_noser;\n    return f_irq ? res_irq : res_def;",
     "/IRQ with /NOSER keeps the interrupt part, as INIT does"),
    ("the pool not held to its range",
     "    return v < PKG_POOL_MIN ? PKG_POOL_MIN : v > PKG_POOL_MAX ? PKG_POOL_MAX : v;",
     "    return v;",
     "the pool held to 1536..6592 KB"),
    ("the pool switch not read",
     "            v = strtoul(w + 6, NULL, 10);",
     "            v = v;",
     "the switch before the file"),
    ("a pool switch not decimal taken",
     "        if (i == n)\n            v = strtoul",
     "        if (i > 6)\n            v = strtoul",
     "a switch value not decimal is not taken"),
    ("the file's pool not read",
     "    unsigned long v = have ? file : def;",
     "    unsigned long v = def;",
     "the file's pool"),
]

def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--src", required=True)
    ap.add_argument("--fixtures", required=True)
    altpar.add_arguments(ap)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    a.fixtures = os.path.abspath(a.fixtures)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("pkgalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new, named) = item
        # the source has CR LF line ends; an alteration of several lines is written with LF
        old, new = old.replace("\n", "\r\n"), new.replace("\n", "\r\n")
        if text.count(old) != 1:
            print("pkgalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcupkg.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "pkgtest.exe" if os.name == "nt" else "pkgtest")
        c = [x.replace("{src}", src).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("pkgalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        os.makedirs(os.path.join(d, "w"), exist_ok=True)
        r = altpar.run([exe, os.path.join(d, "w")], cwd=d, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        with open(os.path.join(d, "out.txt"), "wb") as f:
            f.write(r.stdout)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode != 1 or "FAIL " + named not in fails:
            print("pkgalter: %d (%s): expected FAIL %s, got exit %d and %s" %
                  (n, what, named, r.returncode, "; ".join(fails) or "no failed check"))
            return 1
        print("pkgalter: %d (%s): failed as it must, FAIL %s" % (n, what, named))
        return 0

    rcs = altpar.run_ordered(one, enumerate(ALTERATIONS, 1), altpar.jobs_from(a),
                             suite="pkgalter", name=lambda item: item[1][0])
    if rcs is None:
        sys.exit(130)
    bad = sum(rcs)
    print("pkgalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
