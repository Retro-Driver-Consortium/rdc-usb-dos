#!/usr/bin/env python3
"""Check the DOS-owned WINUSB candidates against their arrival records.

check verifies the WINUSB 1.2 candidate against its manifest and the
WINUSB 1.4-pre candidate against its manifest and snapshot plan. Pass
--source-dir to compare the 1.4-pre candidate against a snapshot copy.
make-1.4-pre copies that snapshot using --source-dir or RDCU_WINUSB14PRE.
self-test exercises the snapshot check and the DOS range checks.
citations counts original names using the generic tools at --core DIR.
"""

import argparse
import hashlib
import io
import json
import os
import re
import subprocess
import sys
from unittest.mock import patch

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
PLAN = os.path.join(HERE, "candidate-winusb.json")
MAP = os.path.join(HERE, "renames-winusb.json")
PLAN14 = os.path.join(HERE, "candidate-winusb-1.4-pre.json")


def read_json(path):
    with open(path, encoding="ascii") as f:
        return json.load(f)


def core_tool(args, name):
    path = os.path.join(args.core, "scripts", "arrival", name)
    if not os.path.isfile(path):
        raise SystemExit("arrival.py: no %s in %s" % (name, os.path.dirname(path)))
    return path


def run(cmd):
    print("> " + " ".join(os.path.relpath(c, REPO_ROOT) if os.path.isabs(c) and
                          c.startswith(REPO_ROOT) else c for c in cmd))
    sys.stdout.flush()
    return subprocess.call(cmd)


def manifest_lines(path):
    try:
        with open(path, "rb") as f:
            return f.read().decode("ascii").split("\r\n")
    except UnicodeDecodeError as e:
        raise SystemExit("FAIL %s: manifest is not ASCII: %s" % (rel_path(path), e)) from None


def read_manifest(path):
    lines = manifest_lines(path)
    head = lines[0].split("\t")
    return [dict(zip(head, l.split("\t"))) for l in lines[1:] if l]


def manifest_head(path):
    return manifest_lines(path)[0].split("\t")


MANIFEST12_HEAD = ["file_here", "source_path", "source_commit", "source_blob_sha1", "sha256_here",
                   "notices_in_source", "notices_kept", "changed_on_arrival", "design_record"]
PROVENANCE = os.path.join(REPO_ROOT, "docs", "provenance", "winusb-arrival.tsv")


def folder_faults(plan, rows):
    """every file in a candidate's folder is a row of its manifest, but its README and the manifest"""
    listed = set(r.get("file_here") for r in rows)
    keep = {plan["dest"] + "/README.md", plan["manifest"]}
    fails = []
    for d, _, names in os.walk(os.path.join(REPO_ROOT, *plan["dest"].split("/"))):
        for nm in names:
            rel = os.path.relpath(os.path.join(d, nm), REPO_ROOT).replace(os.sep, "/")
            if rel not in listed and rel not in keep:
                fails.append("%s: in the candidate's folder, not in its manifest" % rel)
    return fails


def check_candidate(plan, provenance=PROVENANCE):
    """Check the original candidate against its local plan and arrival manifest,
    and each file against its first arrival as the provenance records it."""
    if manifest_head(os.path.join(REPO_ROOT, plan["manifest"])) != MANIFEST12_HEAD:
        # a column under another name reads as a column left out: no row is read
        print("FAIL %s: its columns are not %s" % (plan["manifest"], " ".join(MANIFEST12_HEAD)))
        print("WINUSB 1.2 candidate integrity: not read")
        return True
    rows = read_manifest(os.path.join(REPO_ROOT, plan["manifest"]))
    expected = {it["source"]: it for it in plan["files"]}
    arrived = {}
    for a in read_manifest(provenance):
        if a.get("version") == "WINUSB 1.2" and a.get("file_here", "").startswith(plan["dest"] + "/"):
            if a["file_here"] in arrived:
                arrived[a["file_here"]] = None
            else:
                arrived[a["file_here"]] = a
    fails = []
    if not rows or not expected:
        fails.append("%s: no files in the plan or no rows in the manifest" % plan["manifest"])
    for r in rows:
        src = r.get("source_path")
        item = expected.pop(src, None)
        if item is None:
            fails.append("%s: unexpected or duplicate manifest row" % src)
            continue
        rel = plan["dest"] + "/" + item.get("dest", src.removeprefix("src/"))
        if r.get("file_here") != rel or r.get("source_commit") != plan["source_commit"]:
            fails.append("%s: provenance does not match the plan" % src)
            continue
        if r.get("design_record") != item.get("record", plan["design_record"]):
            fails.append("%s: design_record is not the plan's" % src)
        try:
            with open(os.path.join(REPO_ROOT, rel), "rb") as f:
                data = f.read()
        except OSError as e:
            fails.append("%s: %s" % (rel, e))
            continue
        digest = hashlib.sha256(data).hexdigest()
        if digest != r.get("sha256_here"):
            fails.append("%s: SHA-256 is not the manifest's" % rel)
        a = arrived.pop(rel, None)
        if a is None:
            fails.append("%s: no one row of its arrival in the provenance" % rel)
        elif (a.get("source_path") != src or a.get("source_blob_sha1") != r.get("source_blob_sha1") or
              digest != a.get("arrival_sha256") or
              hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest() != a.get("arrival_blob_sha1")):
            fails.append("%s: not the file, source or source blob its arrival records" % rel)
    fails.extend("%s: in the plan, not in the manifest" % src for src in expected)
    fails.extend(folder_faults(plan, rows))
    for fault in fails:
        print("FAIL " + fault)
    print("WINUSB 1.2 candidate integrity: %d files, %d differences" % (len(rows), len(fails)))
    return bool(fails)


MANIFEST14_HEAD = ["file_here", "source_path", "source_sha256", "sha256_here",
                   "notices_in_source", "notices_kept", "changed_on_arrival",
                   "design_record"]


def text_faults(rel, data):
    """A file of the snapshot candidate: the text rules AGENTS.md sets, which
    the snapshot's own files already keep."""
    fails = []
    if any(b >= 0x80 for b in data):
        fails.append("%s: a byte of 0x80 or above" % rel)
    if data.count(b"\n") != data.count(b"\r\n"):
        fails.append("%s: a line ending that is not CRLF" % rel)
    if b"\r" in data.replace(b"\r\n", b""):
        fails.append("%s: a CR that is not part of CRLF" % rel)
    if any(b < 0x20 and b not in (9, 10, 13) for b in data):
        fails.append("%s: a control byte other than TAB, CR or LF" % rel)
    return fails


def snapshot_faults(rows, plan, root, opener=open):
    """The faults of the second candidate, from its manifest's rows: each file
    here is its snapshot file byte for byte, as the plan pins it by SHA-256.
    A copy of the snapshot is not needed: the pins are the plan's."""
    fails = []
    lines = 0
    listed = set()
    pins = plan["source_files"]
    rec = dict((it["source"], it["record"]) for it in plan["files"])
    dest = dict((it["source"], plan["dest"] + "/" + it["dest"]) for it in plan["files"])
    for r in rows:
        rel = r.get("file_here", "?")
        src = r.get("source_path")
        listed.add(src)
        if src not in pins:
            fails.append("%s: %s is not the plan's" % (rel, src))
            continue
        if rel != dest[src]:
            fails.append("%s: not the destination of %s" % (rel, src))
        if r.get("design_record") != rec.get(src):
            fails.append("%s: design_record is not the plan's" % rel)
        try:
            with opener(os.path.join(root, *rel.split("/")), "rb") as f:
                dst = f.read()
        except OSError as e:
            fails.append("%s: not read: %s" % (rel, e.strerror or e))
            continue
        lines += dst.count(b"\n")
        fails.extend(text_faults(rel, dst))
        sha = hashlib.sha256(dst).hexdigest()
        if sha != r.get("sha256_here"):
            fails.append("%s: SHA-256 is not the manifest's" % rel)
        if r.get("source_sha256") != pins[src]:
            fails.append("%s: the source SHA-256 is not the plan's" % rel)
        elif sha != pins[src]:
            fails.append("%s: differs from its snapshot file" % rel)
        if r.get("changed_on_arrival") != "none":
            fails.append("%s: changed on arrival, and the copy must be the snapshot's" % rel)
        for col in ("notices_in_source", "notices_kept", "design_record"):
            if not r.get(col):
                fails.append("%s: the row has no %s" % (rel, col))
    for src in pins:
        if src not in listed:
            fails.append("%s: in the plan, not in the manifest" % src)
    if not rows or not plan["files"]:
        fails.append("no files in the snapshot plan or no rows in its manifest")
    if len(rows) != len(plan["files"]):
        fails.append("%d rows in the manifest, %d in the plan"
                     % (len(rows), len(plan["files"])))
    return fails, lines


def snapshot_source_faults(plan, src_root):
    """Each file here is the file of the copy at --source-dir, byte for byte,
    and that file's SHA-256 is the plan's."""
    fails = []
    for it in plan["files"]:
        src = it["source"]
        try:
            with open(os.path.join(src_root, *src.split("/")), "rb") as f:
                data = f.read()
        except OSError as e:
            fails.append("%s: not read from the copy: %s" % (src, e.strerror or e))
            continue
        if hashlib.sha256(data).hexdigest() != plan["source_files"][src]:
            fails.append("%s: the copy's SHA-256 is not the plan's" % src)
        try:
            with open(os.path.join(REPO_ROOT, plan["dest"], *it["dest"].split("/")),
                      "rb") as f:
                here = f.read()
        except OSError as e:
            fails.append("%s: not read: %s" % (src, e.strerror or e))
            continue
        if here != data:
            fails.append("%s: differs from the copy's file" % src)
    return fails


def cmd_make14(args):
    plan = read_json(PLAN14)
    src_root = args.source_dir or os.environ.get(plan["source_env"])
    if not src_root:
        raise SystemExit("arrival.py: name a copy of WINUSB 1.4-pre with --source-dir or %s"
                         % plan["source_env"])
    rows = ["\t".join(MANIFEST14_HEAD)]
    for it in plan["files"]:
        src = it["source"]
        try:
            with open(os.path.join(src_root, *src.split("/")), "rb") as f:
                data = f.read()
        except OSError as e:
            raise SystemExit("arrival.py: %s: not read: %s" % (src, e.strerror or e))
        sha = hashlib.sha256(data).hexdigest()
        want = plan["source_files"][src]
        if sha != want:
            raise SystemExit("arrival.py: %s: SHA-256 %s, the plan's %s" % (src, sha, want))
        faults = text_faults(src, data)
        if faults:
            raise SystemExit("arrival.py: " + "; ".join(faults))
        rel = plan["dest"] + "/" + it["dest"]
        full = os.path.join(REPO_ROOT, *rel.split("/"))
        folder = os.path.dirname(full)
        if not os.path.isdir(folder):
            os.makedirs(folder)
        with open(full, "wb") as f:
            f.write(data)
        rows.append("\t".join([rel, src, sha, sha, "none", "none to keep", "none",
                               it["record"]]))
        print("wrote %s (%d bytes, SHA-256 %s)" % (rel, len(data), sha))
    path = os.path.join(REPO_ROOT, plan["manifest"])
    with open(path, "wb") as f:
        f.write(("\r\n".join(rows) + "\r\n").encode("ascii"))
    print("%s: %d files" % (plan["manifest"], len(plan["files"])))
    return 0


def cmd_check14(args):
    plan = read_json(PLAN14)
    path = os.path.join(REPO_ROOT, plan["manifest"])
    if not os.path.isfile(path):
        print("FAIL %s: no manifest" % plan["manifest"])
        print("snapshot comparison: 0 files, 0 lines, 1 differences")
        return 1
    if manifest_head(path) != MANIFEST14_HEAD:
        print("FAIL %s: its columns are not %s" % (plan["manifest"], " ".join(MANIFEST14_HEAD)))
        print("snapshot comparison: 0 files, 0 lines, 1 differences")
        return 1
    rows = read_manifest(path)
    fails, lines = snapshot_faults(rows, plan, REPO_ROOT)
    fails.extend(folder_faults(plan, rows))
    if args.source_dir:
        copy = snapshot_source_faults(plan, args.source_dir)
        print("snapshot copy: %d files, %d differences" % (len(plan["files"]), len(copy)))
        fails.extend(copy)
    for f in fails:
        print("FAIL " + f)
    print("snapshot comparison: %d files, %d lines, %d differences"
          % (len(rows), lines, len(fails)))
    return 1 if fails else 0


PROVENANCE_HEAD = ["version", "source_path", "source_sha256", "source_blob_sha1", "file_here",
                   "arrival_commit", "arrival_sha256", "arrival_blob_sha1", "evidence"]
RECORD_0013 = os.path.join(REPO_ROOT, "docs", "design", "0013-winusb-1.4-study.md")
SNAPSHOT_MAPS = [os.path.join(HERE, n + "-ranges.json") for n in ("atst", "boot", "cam", "camprog", "mix", "sound")]
LF_TO_CRLF = "line endings LF to CRLF"
HEX = {40: re.compile(r"[0-9a-f]{40}\Z"), 64: re.compile(r"[0-9a-f]{64}\Z")}


def git_blob_id(data):
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def snapshot_pins(path=RECORD_0013):
    """The SHA-256 of each WINUSB 1.4-pre file design record 0013 read, from its table of
    files read (section 8): the pins every snapshot source of the provenance is held to."""
    pins = {}
    twice = []
    with open(path, "rb") as f:
        for ln in f.read().decode("ascii").split("\r\n"):
            mt = re.match(r"\| `(src/[^`]+)`[^|]*\| `([0-9a-f]{64})` \|", ln)
            if mt:
                if pins.setdefault(mt.group(1), mt.group(2)) != mt.group(2):
                    twice.append(mt.group(1))
    return pins, twice


def provenance_row_faults(r, arrived, pins, change12, blob14, source12):
    """The faults of one provenance row. arrived: the file's bytes at its arrival commit as
    git stores them (None if not read); pins: the snapshot's SHA-256 pins; change12: the
    1.2 candidate manifest's changed_on_arrival for the row's file (None if not a candidate
    file); blob14: the git blob id of the 1.4-pre candidate's copy of the row's source (None
    if the source has no copy there); source12: a WINUSB 1.2 source's bytes from a clone
    (None if none was given). Returns (faults, checked): checked is False when the row's
    source hashes could not be checked here."""
    fails = []
    tag = "%s %s -> %s" % (r.get("version"), r.get("source_path"), r.get("file_here"))
    for col, n in (("source_sha256", 64), ("arrival_commit", 40), ("arrival_sha256", 64),
                   ("arrival_blob_sha1", 40)):
        if not HEX[n].match(r.get(col) or ""):
            fails.append("%s: %s is not %d hex digits" % (tag, col, n))
    if r.get("source_blob_sha1") != "-" and not HEX[40].match(r.get("source_blob_sha1") or ""):
        fails.append("%s: source_blob_sha1 is neither 40 hex digits nor -" % tag)
    if r.get("version") == "WINUSB 1.2" and not HEX[40].match(r.get("source_blob_sha1") or ""):
        fails.append("%s: a WINUSB 1.2 source has a commit, so its blob id is 40 hex digits" % tag)
    if arrived is None:
        fails.append("%s: the file is not in its arrival commit" % tag)
    else:
        crlf = arrived.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
        if hashlib.sha256(crlf).hexdigest() != r.get("arrival_sha256") or \
                git_blob_id(crlf) != r.get("arrival_blob_sha1"):
            fails.append("%s: not the file its arrival commit holds (SHA-256 or blob id)" % tag)
    checked = True
    if r.get("version") == "WINUSB 1.4-pre":
        pin = pins.get(r.get("source_path"))
        if pin is None:
            fails.append("%s: a source no pin names (record 0013, the plan, a map)" % tag)
        elif r.get("source_sha256") != pin:
            fails.append("%s: source_sha256 is not the snapshot's pin" % tag)
        want = blob14 if blob14 is not None else "-"
        if r.get("source_blob_sha1") != want:
            fails.append("%s: source_blob_sha1 is not %s" % (
                tag, "the candidate copy's" if blob14 is not None else "- (no copy of the source here)"))
    elif r.get("version") == "WINUSB 1.2":
        sources = []                # the source's bytes as far as they can be read here
        if change12 is not None:    # a file of the 1.2 candidate: its plan allows LF to CRLF alone
            if change12 != LF_TO_CRLF:
                fails.append("%s: changed_on_arrival is not \"%s\", the only change the 1.2 "
                             "candidate's plan allows" % (tag, LF_TO_CRLF))
            elif arrived is not None:
                sources.append(arrived.replace(b"\r\n", b"\n"))
        if source12 is not None:
            sources.append(source12)
        checked = change12 is not None or source12 is not None
        for data in sources:
            if hashlib.sha256(data).hexdigest() != r.get("source_sha256") or \
                    git_blob_id(data) != r.get("source_blob_sha1"):
                fails.append("%s: not the source file's SHA-256 or blob id" % tag)
                break
    else:
        fails.append("%s: version is neither WINUSB 1.2 nor WINUSB 1.4-pre" % tag)
    return fails, checked


# The rows a design record, not a map, gives: WINUSB 1.4-pre's usbtree.c differences that design record
# 0024 (E8) writes into the USB Tree's files, whose lines the WINUSB 1.2 map places.
RECORD_ROWS = [
    ("WINUSB 1.4-pre", "src/win/usbtree.c", "src/wintools/rdcutree.c", "docs/design/0024-usb-tree-windows-3.md, E8"),
    ("WINUSB 1.4-pre", "src/win/usbtree.c", "src/wintools/rdcutrls.c", "docs/design/0024-usb-tree-windows-3.md, E8"),
]
DOS_MAP = os.path.join(HERE, "dos-ranges.json")


def rel_path(path):
    return os.path.relpath(path, REPO_ROOT).replace(os.sep, "/")


def map_pairs(path):
    """a range map's (source, destination) pairs"""
    out = set()
    ranges = read_json(path).get("ranges")
    if not isinstance(ranges, list) or not all(isinstance(x, dict) for x in ranges):
        raise SystemExit("arrival.py: %s: its ranges are not a list of ranges" % path)
    for x in ranges:
        if x.get("dest") is not None:
            if not isinstance(x.get("dest"), str) or not isinstance(x.get("source"), str):
                raise SystemExit("arrival.py: %s: a range whose source or destination is not a path" % path)
            out.add((x["source"], x["dest"]))
    return out


def expected_rows(plan12, plan14):
    """The rows the provenance must hold, each (version, source_path, file_here) -> evidence: a row for each
    file of the two candidates (its evidence the manifest's or the plan's design record), for each
    (source, destination) pair of the snapshot maps, for each pair of the WINUSB 1.2 map whose source is not
    a file of the 1.2 candidate (a source taken by range only), and RECORD_ROWS."""
    out = {}
    for m in read_manifest(os.path.join(REPO_ROOT, plan12["manifest"])):
        out[("WINUSB 1.2", m.get("source_path"), m.get("file_here"))] = m.get("design_record")
    for it in plan14["files"]:
        out[("WINUSB 1.4-pre", it["source"], plan14["dest"] + "/" + it["dest"])] = it["record"]
    for m in SNAPSHOT_MAPS:
        for src, dest in map_pairs(m):
            out[("WINUSB 1.4-pre", src, dest)] = rel_path(m)
    sources12 = set(it["source"] for it in plan12["files"])
    for src, dest in map_pairs(DOS_MAP):
        if src not in sources12:
            out[("WINUSB 1.2", src, dest)] = rel_path(DOS_MAP)
    for v, src, dest, ev in RECORD_ROWS:
        out[(v, src, dest)] = ev
    return out


def first_adds():
    """each path's first arrival on this branch: the oldest commit that adds it (merges add nothing)"""
    try:
        out = subprocess.check_output(["git", "-C", REPO_ROOT, "log", "--diff-filter=A", "--name-only",
                                       "--format=@%H", "HEAD"], stderr=subprocess.DEVNULL)
    except (OSError, subprocess.CalledProcessError):
        return {}
    first, cur = {}, None
    for ln in out.decode("utf-8", "replace").splitlines():
        if ln.startswith("@"):
            cur = ln[1:]
        elif ln:
            first[ln] = cur         # the log runs newest first: the last seen is the oldest
    return first


def git_parents(commit):
    try:
        out = subprocess.check_output(["git", "-C", REPO_ROOT, "rev-list", "--parents", "-n", "1", commit],
                                      stderr=subprocess.DEVNULL)
    except (OSError, subprocess.CalledProcessError):
        return []
    return out.decode("ascii").split()[1:]


def git_bytes(repo, ref):
    try:
        return subprocess.check_output(["git", "-C", repo, "cat-file", "blob", ref],
                                       stderr=subprocess.DEVNULL)
    except (OSError, subprocess.CalledProcessError):
        return None


def revised_arrival_faults(row, first_sha, first, revised):
    faults = []
    name = row["file_here"]
    if first is not None:
        first = first.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
    if first is None or hashlib.sha256(first).hexdigest() != first_sha:
        faults.append("%s: the revised map's first arrival SHA-256 does not match" % name)
    if revised is None or hashlib.sha256(revised).hexdigest() != row["arrival_sha256"] or \
            git_blob_id(revised) != row["arrival_blob_sha1"]:
        faults.append("%s: revised source does not match the provenance hashes" % name)
    return faults


def check_provenance(args, provenance=PROVENANCE):
    """Each row of docs/provenance/winusb-arrival.tsv against what can be read here: the
    file at its arrival commit (an ancestor of HEAD); a snapshot source's SHA-256 against
    the snapshot's pins (record 0013's files read, the plan's and the maps') and its blob
    id against the 1.4-pre candidate's copy; a 1.2 candidate file's source hashes against
    the arrived bytes, its only change LF to CRLF. A 1.2 source with no copy here is
    checked only with --winusb12 DIR, a clone of WINUSB 1.2."""
    lines = manifest_lines(provenance)
    head = lines[0].split("\t")
    rows = read_manifest(provenance)
    fails = ["%s: a row of %d columns" % (ln.split("\t")[0], len(ln.split("\t")))
             for ln in lines[1:] if ln and len(ln.split("\t")) != len(head)]
    if head != PROVENANCE_HEAD:
        print("FAIL %s: its columns are not %s" % (rel_path(provenance), " ".join(PROVENANCE_HEAD)))
        print("provenance: not read")
        return True
    plan12 = read_json(PLAN)
    plan14 = read_json(PLAN14)
    if manifest_head(os.path.join(REPO_ROOT, plan12["manifest"])) != MANIFEST12_HEAD:
        # the rows below are read through the 1.2 candidate's manifest: not with other columns
        print("FAIL %s: its columns are not %s" % (plan12["manifest"], " ".join(MANIFEST12_HEAD)))
        print("provenance: not read")
        return True
    pins, twice = snapshot_pins()
    fails.extend("%s: two SHA-256s in record 0013's files read" % src for src in twice)
    # The snapshot's source pins and the historical pins of revised arrivals.
    maps = [(os.path.basename(path), read_json(path)) for path in SNAPSHOT_MAPS]
    revisions = {}
    for name, plan in maps:
        for dest, first_sha in plan.get("revised_arrivals", {}).items():
            if dest not in plan.get("destinations", []) or not HEX[64].match(first_sha):
                fails.append("%s: invalid first arrival pin for %s" % (name, dest))
                continue
            revisions[("scripts/arrival/" + name, dest)] = first_sha
    for where, files in [("the 1.4-pre plan", plan14["source_files"])] + [
            (name, plan.get("source_files", {})) for name, plan in maps]:
        if not isinstance(files, dict):
            fails.append("%s: its source_files is not a table of paths and SHA-256s" % where)
            continue
        for src, sha in files.items():
            if pins.setdefault(src, sha) != sha:
                fails.append("%s: the SHA-256 %s gives is not record 0013's or another map's"
                             % (src, where))
    # a candidate file whose manifest row gives no change reads as "", never as a source taken by range
    change12 = dict((m.get("file_here"), m.get("changed_on_arrival") or "")
                    for m in read_manifest(os.path.join(REPO_ROOT, plan12["manifest"])))
    blob14 = {}
    for it in plan14["files"]:
        try:
            with open(os.path.join(REPO_ROOT, plan14["dest"], *it["dest"].split("/")), "rb") as f:
                blob14[it["source"]] = git_blob_id(f.read())
        except OSError:
            pass                    # the snapshot check reports the missing copy
    expected = expected_rows(plan12, plan14)
    firsts = first_adds()
    unchecked = []
    seen = set()
    commits = {}
    for r in rows:
        if len(r) != len(PROVENANCE_HEAD):
            continue                # reported above
        ev = r["evidence"]
        key = (r["version"], r["source_path"], r["file_here"])
        if key in seen:
            fails.append("%s %s -> %s: a row given twice" % key)
        seen.add(key)
        if key not in expected:
            fails.append("%s %s -> %s: a row no plan, map or record gives" % key)
        elif ev != expected[key]:
            fails.append("%s %s -> %s: its evidence is not %s" % (key + (expected[key],)))
        if ev.startswith("docs/design/") and not os.path.isfile(os.path.join(REPO_ROOT, ev.split(",")[0])):
            fails.append("%s: its evidence %s is not a design record here" % (r["file_here"], ev))
        if r["arrival_commit"] != firsts.get(r["file_here"]):
            fails.append("%s: arrival_commit is not the commit that first adds it (%s)"
                         % (r["file_here"], firsts.get(r["file_here"])))
        c = r["arrival_commit"]
        if c not in commits:
            commits[c] = HEX[40].match(c) is not None and subprocess.call(
                ["git", "-C", REPO_ROOT, "merge-base", "--is-ancestor", c, "HEAD"],
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) == 0
        if not commits[c]:
            fails.append("%s: arrival_commit %s is not a commit of this branch's history"
                         % (r["file_here"], c))
            arrived = None
        else:
            arrived = git_bytes(REPO_ROOT, "%s:%s" % (c, r["file_here"]))
            # the commit of its first arrival: the file is in none of that commit's parents
            for parent in git_parents(c):
                if subprocess.call(["git", "-C", REPO_ROOT, "cat-file", "-e", "%s:%s" % (parent, r["file_here"])],
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) == 0:
                    fails.append("%s: already in %s, a parent of arrival_commit %s, which is not its "
                                 "first arrival" % (r["file_here"], parent, c))
                    break
            if arrived is not None and ev.startswith("docs/design/") and \
                    os.path.basename(r["source_path"]).encode("ascii") not in arrived:
                fails.append("%s: does not name its source %s" % (r["file_here"], r["source_path"]))
        source12 = None
        if r["version"] == "WINUSB 1.2" and args.winusb12:
            source12 = git_bytes(args.winusb12, "%s:%s" % (plan12["source_commit"], r["source_path"]))
            if source12 is None:
                fails.append("%s: not read from %s at %s" % (r["source_path"], args.winusb12,
                                                             plan12["source_commit"]))
                continue
        first_sha = revisions.pop((ev, r["file_here"]), None)
        if first_sha is not None:
            # The map pins the historical bytes, and the row pins the revised file.
            try:
                with open(os.path.join(REPO_ROOT, r["file_here"]), "rb") as src:
                    revised = src.read()
            except OSError:
                revised = None
            fails.extend(revised_arrival_faults(r, first_sha, arrived, revised))
            arrived = revised
        f, ok = provenance_row_faults(r, arrived, pins, change12.get(r["file_here"]),
                                      blob14.get(r["source_path"]), source12)
        fails.extend(f)
        if not ok:
            unchecked.append(r)
    fails.extend("%s %s -> %s: no row of its arrival" % key for key in sorted(set(expected) - seen))
    fails.extend("%s: no provenance row for the revised destination %s" % key
                 for key in sorted(revisions))
    if not rows:
        fails.append("%s: no rows" % provenance)
    for fault in fails:
        print("FAIL " + fault)
    for r in unchecked:
        print("source hashes recorded, not checked (no copy of the source here; --winusb12 DIR "
              "checks them): %s %s" % (r["version"], r["source_path"]))
    print("provenance: %d rows, %d differences, %d rows' source hashes not checked"
          % (len(rows), len(fails), len(unchecked)))
    return bool(fails)


def cmd_check(args):
    original = check_candidate(read_json(PLAN))
    snapshot = cmd_check14(args)
    prov = check_provenance(args)
    return int(bool(original or snapshot or prov))


def opener_for(files):
    def f(path, mode):
        if path not in files:
            raise FileNotFoundError(2, "No such file or directory")
        return io.BytesIO(files[path])
    return f


def self_test14():
    """Check manifest loading and snapshot_faults with in-memory files."""
    manifest = os.path.join(REPO_ROOT, "candidate", "test-manifest.tsv")
    with patch("builtins.open", opener_for({manifest: b"file_here\r\ncand/a.c\r\n"})):
        try:
            rows = read_manifest(manifest)
        except SystemExit as e:
            print("ERROR: arrival self-test: ASCII manifest refused: %s" % e)
            return None
        if rows != [{"file_here": "cand/a.c"}]:
            print("ERROR: arrival self-test: the ASCII manifest gave the wrong rows")
            return None
    with patch("builtins.open", opener_for({manifest: b"file_here\r\n\xff\r\n"})):
        try:
            read_manifest(manifest)
        except SystemExit as e:
            if not str(e).startswith("FAIL candidate/test-manifest.tsv: manifest is not ASCII:"):
                print("ERROR: arrival self-test: unexpected manifest refusal: %s" % e)
                return None
        else:
            print("ERROR: arrival self-test: a non-ASCII manifest was accepted")
            return None
    good = b"A\r\nB\r\n"
    sha = hashlib.sha256(good).hexdigest()
    plan = {"dest": "cand", "source_files": {"src/a/b.c": sha},
            "files": [{"source": "src/a/b.c", "dest": "a/b.c", "record": "r"}]}
    here = "cand/a/b.c"

    def row(**kw):
        r = {"file_here": here, "source_path": "src/a/b.c",
             "source_sha256": sha, "sha256_here": sha,
             "notices_in_source": "none", "notices_kept": "none to keep",
             "changed_on_arrival": "none", "design_record": "r"}
        r.update(kw)
        return r

    def run(rows, data, plan=plan):
        return snapshot_faults(rows, plan, "root", opener=opener_for(data))[0]

    key = os.path.join("root", "cand", "a", "b.c")
    cases = [
        ("a right copy", [row()], {key: good}, None),
        ("a byte changed", [row()], {key: b"A\r\nC\r\n"},
         "differs from its snapshot file"),
        ("an LF alone", [row()], {key: b"A\nB\r\n"},
         "a line ending that is not CRLF"),
        ("a CR that is not part of CRLF", [row()], {key: b"A\rB\r\n"},
         "a CR that is not part of CRLF"),
        ("a byte of 0x80", [row()], {key: b"A\x80B\r\n"},
         "a byte of 0x80 or above"),
        ("a control byte", [row()], {key: b"A\x01B\r\n"},
         "a control byte"),
        ("a row not in the plan", [row(source_path="src/x.c")], {key: good},
         "is not the plan's"),
        ("a plan file with no row", [], {}, "in the plan, not in the manifest"),
        ("a source hash not the plan's", [row(source_sha256="0" * 64)],
         {key: good}, "the source SHA-256 is not the plan's"),
        ("a changed arrival", [row(changed_on_arrival="LF to CRLF")],
         {key: good}, "changed on arrival"),
        ("a file in the wrong place", [row(file_here="cand/x/b.c")],
         {key: good}, "not the destination of"),
        ("a missing file", [row()], {}, "not read"),
        ("a design record not the plan's", [row(design_record="x")],
         {key: good}, "design_record is not the plan's"),
        ("an empty column", [row(notices_kept="")], {key: good},
         "the row has no notices_kept"),
        ("a row too many", [row(), row()], {key: good},
         "2 rows in the manifest, 1 in the plan"),
    ]
    for what, rows, data, want in cases:
        got = run(rows, data)
        if want is None:
            if got:
                print("ERROR: arrival self-test: %s: %s. The check is broken; nothing was "
                      "checked." % (what, got[0]))
                return None
        elif not any(want in f for f in got):
            print("ERROR: arrival self-test: %s was not caught as %s. The check is broken; "
                  "nothing was checked." % (what, want))
            return None
    return len(cases) + 2


def self_test_provenance():
    """Cases for provenance_row_faults, in memory: a right row of each kind and the faults
    it must catch. Returns the number of cases, or None when one fails."""
    lf = b"A\nB\n"
    crlf = b"A\r\nB\r\n"
    pin = hashlib.sha256(crlf).hexdigest()
    pins = {"src/s.c": pin}

    def row12(**kw):
        r = {"version": "WINUSB 1.2", "source_path": "src/s.c",
             "source_sha256": hashlib.sha256(lf).hexdigest(), "source_blob_sha1": git_blob_id(lf),
             "file_here": "candidate/winusb/s.c", "arrival_commit": "a" * 40,
             "arrival_sha256": hashlib.sha256(crlf).hexdigest(), "arrival_blob_sha1": git_blob_id(crlf),
             "evidence": "e"}
        r.update(kw)
        return r

    def row14(**kw):
        r = row12(version="WINUSB 1.4-pre", source_sha256=pin, source_blob_sha1=git_blob_id(crlf))
        r.update(kw)
        return r
    z40, z64 = "0" * 40, "0" * 64
    # (what, row, arrived bytes, change12, blob14, source12, a word of the fault or None, checked)
    cases = [
        ("a right 1.2 candidate row", row12(), lf, LF_TO_CRLF, None, None, None, True),
        ("a 1.2 source SHA-256 changed", row12(source_sha256=z64), lf, LF_TO_CRLF, None, None,
         "source file's", True),
        ("a 1.2 source blob changed", row12(source_blob_sha1=z40), lf, LF_TO_CRLF, None, None,
         "source file's", True),
        ("an arrival SHA-256 changed", row12(arrival_sha256=z64), lf, LF_TO_CRLF, None, None,
         "arrival commit holds", True),
        ("an arrival blob changed", row12(arrival_blob_sha1=z40), lf, LF_TO_CRLF, None, None,
         "arrival commit holds", True),
        ("a file not in its arrival commit", row12(), None, LF_TO_CRLF, None, None,
         "not in its arrival commit", True),
        ("a 1.2 range row with no copy of its source", row12(file_here="src/x.c"), lf, None,
         None, None, None, False),
        ("a 1.2 range row checked against a clone", row12(file_here="src/x.c",
         arrival_sha256=hashlib.sha256(b"X\r\n").hexdigest(), arrival_blob_sha1=git_blob_id(b"X\r\n")),
         b"X\n", None, None, lf, None, True),
        ("a 1.2 range row not the clone's source", row12(file_here="src/x.c", source_sha256=z64,
         arrival_sha256=hashlib.sha256(b"X\r\n").hexdigest(), arrival_blob_sha1=git_blob_id(b"X\r\n")),
         b"X\n", None, None, lf, "source file's", True),
        ("a 1.2 candidate file changed beyond line endings", row12(), lf, "renamed", None, None,
         "changed_on_arrival is not", True),
        ("a 1.2 candidate file whose manifest gives no change", row12(), lf, "", None, None,
         "changed_on_arrival is not", True),
        ("a 1.2 candidate file whose clone source is another file", row12(), lf, LF_TO_CRLF, None,
         b"Z", "source file's", True),
        ("a right 1.4-pre candidate row", row14(), crlf, None, git_blob_id(crlf), None, None, True),
        ("a 1.4-pre source SHA-256 not the pin", row14(source_sha256=z64), crlf, None,
         git_blob_id(crlf), None, "not the snapshot's pin", True),
        ("a 1.4-pre source no pin names", row14(source_path="src/y.c"), crlf, None, None, None,
         "no pin names", True),
        ("a 1.4-pre source blob not the copy's", row14(source_blob_sha1=z40), crlf, None,
         git_blob_id(crlf), None, "the candidate copy's", True),
        ("a 1.4-pre dash where a copy exists", row14(source_blob_sha1="-"), crlf, None,
         git_blob_id(crlf), None, "the candidate copy's", True),
        ("a 1.4-pre blob where no copy exists", row14(), crlf, None, None, None, "no copy", True),
        ("a 1.4-pre dash where no copy exists", row14(source_blob_sha1="-"), crlf, None, None, None,
         None, True),
        ("a hash not hex", row14(arrival_commit="x"), crlf, None, git_blob_id(crlf), None,
         "hex digits", True),
        ("a version unknown", row14(version="WINUSB 1.4"), crlf, None, None, None,
         "version is neither", True),
    ]
    for what, r, arrived, change12, blob14, source12, want, checked in cases:
        got, ok = provenance_row_faults(r, arrived, pins, change12, blob14, source12)
        if (want is None and got) or (want is not None and not any(want in f for f in got)) or \
                ok != checked:
            print("ERROR: arrival self-test: %s: %s. The check is broken; nothing was checked."
                  % (what, got[0] if got else "not caught" if want else "checked=%s" % ok))
            return None
    revised = b"X\r\n"
    row = row14(file_here="src/x.c", arrival_sha256=hashlib.sha256(revised).hexdigest(),
                arrival_blob_sha1=git_blob_id(revised))
    revisions = [
        (lf, revised, None),
        (b"A\nC\n", revised, "first arrival SHA-256"),
        (lf, b"Y\r\n", "revised source"),
    ]
    for first, current, want in revisions:
        got = revised_arrival_faults(row, pin, first, current)
        if (want is None and got) or (want is not None and (len(got) != 1 or want not in got[0])):
            print("ERROR: arrival self-test: revised arrival: expected %s, got %s" % (want, got))
            return None
    return len(cases) + len(revisions)


def cmd_self_test(args):
    rc = run([sys.executable, "-B", os.path.join(HERE, "dosranges.py"), "--self-test",
              "--core", args.core])
    cases = self_test14()
    if cases is None:
        rc = 1
    else:
        print("arrival.py: snapshot check self-test: %d cases" % cases)
    cases = self_test_provenance()
    if cases is None:
        rc = 1
    else:
        print("arrival.py: provenance check self-test: %d cases" % cases)
    return 1 if rc else 0


# The names of WINUSB, its package family and its identifiers, counted for
# the rename steps that follow; nothing is renamed by this count.
NAME_PATTERNS = [
    ("WINUSB", r"WINUSB"), ("WinUsb", r"\bWin[Uu]sb\b"), ("winusb", r"\bwinusb"),
    ("WINU*", r"\bWINU(?:CORE|CD)\b"), ("WINDRV", r"WINDRV"),
    ("WIN_ prefix", r"\bWIN_[A-Z0-9_]+"), ("WINF_", r"\bWINF_[A-Z0-9_]+"),
    ("WINE_", r"\bWINE_[A-Z0-9_]+"), ("CBF_", r"\bCBF_[A-Z0-9_]+"),
    ("win* struct", r"\bstruct\s+win[a-z0-9_]+"),
    ("WINMOUSE etc.", r"\bWIN(?:MOUSE|SOUND|BEEP|WHEEL|CAM|MIX|GRP|DRVCI|INFO|30FIX)\b"),
    ("USBTREE", r"\bUSBTREE\b"), ("INSTUSB/UNINUSB", r"\b(?:INSTUSB|UNINUSB)\b"),
    ("W3CI magic", r"W3CI"), ("WINDISK/WINAUDIO/WINUDF", r"WIN(?:DISK|AUDIO|UDF)"),
    ("PKG_/WIN_ package defines", r"\b(?:PKG_(?:USB|DISK|AUDIO)|WIN_(?:USB|DISK|AUDIO|UDF))\b"),
]


def cmd_citations(args):
    plan = read_json(PLAN)
    dest = os.path.join(REPO_ROOT, plan["dest"])
    out = args.out or os.path.join(REPO_ROOT, "obj", "citations.json")
    if not os.path.isdir(os.path.dirname(os.path.abspath(out))):
        os.makedirs(os.path.dirname(os.path.abspath(out)))
    rc = run([sys.executable, "-B", core_tool(args, "find_citations.py"), "--map", MAP,
              "--out", out, dest])
    if rc:
        return rc
    # With a map of no rows the core's finder reports an empty "old-name"
    # match in every comment; those are left out of the count here.
    found = read_json(out)
    kinds = {}
    for c in found["comments"]:
        for ci in c["citations"]:
            if ci["kind"] == "old-name" and not ci["text"]:
                continue
            kinds.setdefault(ci["kind"], []).append("%s:%s %s" % (
                c["file"], c.get("first_line", "?"), ci["text"]))
    print("Citations in comments, empty old-name matches left out:")
    for k in sorted(kinds):
        print("  %-12s %d" % (k, len(kinds[k])))
        for w in kinds[k]:
            print("      " + w)
    if not kinds:
        print("  none")
    totals = {}
    files = {}
    for r in read_manifest(os.path.join(REPO_ROOT, plan["manifest"])):
        with open(os.path.join(REPO_ROOT, r["file_here"]), "rb") as f:
            text = f.read().decode("ascii")
        for label, pat in NAME_PATTERNS:
            n = len(re.findall(pat, text))
            if n:
                totals[label] = totals.get(label, 0) + n
                files.setdefault(label, set()).add(r["file_here"])
    print("Names of WINUSB in the candidate (occurrences, files):")
    for label, _ in NAME_PATTERNS:
        if label in totals:
            print("  %-28s %6d  %3d" % (label, totals[label], len(files[label])))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("command", choices=["make-1.4-pre", "check", "self-test",
                                        "citations"])
    ap.add_argument("--core", default=os.path.normpath(os.path.join(REPO_ROOT, "..",
                                                                    "rdc-usb-core")))
    ap.add_argument("--source-dir")
    ap.add_argument("--winusb12", help="a clone of WINUSB 1.2: the provenance's 1.2 sources with "
                    "no copy here checked against it too")
    ap.add_argument("--out")
    args = ap.parse_args()
    return {"make-1.4-pre": cmd_make14, "check": cmd_check,
            "self-test": cmd_self_test, "citations": cmd_citations}[args.command](args)


if __name__ == "__main__":
    sys.exit(main())
