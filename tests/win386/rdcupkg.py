"""Exercise the package and dependency gates with copies under --work."""

import argparse
import io
from pathlib import Path
from unittest import mock
import runpy
import shutil
import subprocess
import tarfile
import tempfile


ROOT = Path(__file__).resolve().parents[2]
PACKAGE = runpy.run_path(str(ROOT / "scripts/rdcu-package.py"))
VERIFY = PACKAGE["verify_inputs"]


def rejected(action, expected):
    try:
        action()
    except ValueError as error:
        if expected not in str(error):
            raise
        print(f"Rejected: {error}")
    else:
        raise AssertionError(f"Expected rejection: {expected}")


def stale_package(work):
    prepare = PACKAGE["prepare_package"]
    staged = work / "staged"
    current = prepare(staged)
    # Compute a genuine older-package ID from a source-only alteration.
    manifest = PACKAGE["package_files"]
    fixture = work / "source"
    shutil.copytree(ROOT / "src", fixture / "src")
    # What else the package ID is made of: every file the package script itself reads
    # for it, so that this copy cannot fall behind its list.
    read = set()
    real = Path.read_bytes

    def noted(path):
        read.add(path)
        return real(path)

    with mock.patch.object(Path, "read_bytes", noted):
        manifest()
    for path in sorted(read):
        target = fixture / path.relative_to(ROOT)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, target)
    with (fixture / "src/vxd/rdcuvxd.c").open("ab") as source:
        source.write(b"/* Previous package source. */\r\n")
    manifest.__globals__["ROOT"] = fixture
    try:
        stale = manifest()
    finally:
        manifest.__globals__["ROOT"] = ROOT
    assert stale["rdcupin.inc"] == current["rdcupin.inc"]
    assert stale["rdcupkg.h"] != current["rdcupkg.h"]
    assert len(PACKAGE["package_bytes"](stale["rdcupkg.h"])) == 32
    for name, content in stale.items():
        path = staged / name
        path.write_bytes(content if name != "rdcupin.inc" else content + b"\r\n")
        rejected(lambda: prepare(staged, supplied=True), f"{name}: stale or invalid package")
        path.write_bytes(current[name])
    prepare(staged, supplied=True)


def dirty_dos_inputs(work, core, classes, objects):
    def check(base, store, pin_name, folder):
        candidate = work / ("dirty-" + pin_name) / folder
        shutil.copytree(base / folder, candidate)
        pin = PACKAGE["read_pin"](ROOT / f"src/dos/{pin_name}.commit")
        tree = work / ("dirty-" + pin_name)
        VERIFY(tree, pin, (folder,), objects=store)
        source = sorted(candidate.rglob("*.c"))[0]
        with source.open("ab") as stream:
            stream.write(b"/* Modified DOS-only pin input. */\r\n")
        rejected(lambda: VERIFY(tree, pin, (folder,), objects=store),
                 f"modified pinned input {source.relative_to(tree).as_posix()}")

    check(core, core, "core", "src/usb4")
    check(classes, objects, "class", "src/class/serial")
    check(classes, objects, "class", "src/manufacturer/serial")


def stale_archive(work, classes, archive, objects):
    pin = PACKAGE["read_pin"](ROOT / "src/dos/class.commit")
    paths = PACKAGE["PIN_PATHS"]["class"]
    target = "src/common/rdcuclut.c"
    stale = work / "stale.tar"
    changed = None
    with tarfile.open(archive) as source, tarfile.open(
            stale, "w", format=tarfile.PAX_FORMAT, pax_headers={"comment": pin}) as copy:
        for member in source:
            if member.name == target:
                changed = source.extractfile(member).read() + b"/* Stale export. */\r\n"
                member.size = len(changed)
                copy.addfile(member, io.BytesIO(changed))
            else:
                copy.addfile(member, source.extractfile(member) if member.isfile() else None)
    assert changed is not None
    VERIFY(classes, pin, paths, archive, objects)
    rejected(lambda: VERIFY(classes, pin, paths, stale, objects),
             f"modified pinned archive input {target}")

    # The old gate accepted this matching pair under the expected PAX comment.
    tree = work / "stale-class"
    shutil.copytree(classes / "src", tree / "src")
    (tree / target).write_bytes(changed)
    with tarfile.open(stale) as source:
        assert source.pax_headers["comment"] == pin
        for member in source:
            if member.isfile() and any(member.name.startswith(path + "/") for path in paths):
                assert (tree / member.name).read_bytes() == source.extractfile(member).read()
    rejected(lambda: VERIFY(tree, pin, paths, stale, objects),
             f"modified pinned input {target}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("work", "core", "classes"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--archive", type=Path, help="use an existing pinned class archive")
    parser.add_argument("--objects", type=Path,
                        help="class Git object store when --classes is an exported tree")
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.work) as folder:
        work = Path(folder)
        stale_package(work)
        objects = args.objects or args.classes
        archive = args.archive
        if archive is None:
            archive = work / "class.tar"
            pin = PACKAGE["read_pin"](ROOT / "src/dos/class.commit")
            with archive.open("wb") as stream:
                subprocess.run(
                    ["git", "--no-optional-locks", "-C", str(objects), "archive",
                     "--format=tar", pin, *PACKAGE["PIN_PATHS"]["class"]],
                    stdout=stream, check=True, timeout=120)
        dirty_dos_inputs(work, args.core, args.classes, objects)
        stale_archive(work, args.classes, archive, objects)


if __name__ == "__main__":
    main()
