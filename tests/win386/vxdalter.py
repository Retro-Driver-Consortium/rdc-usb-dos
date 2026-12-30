"""Build each control model and require altered copies to fail their assertions."""

import argparse
import os
from pathlib import Path
import re
import runpy
import struct
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import altpar  # noqa: E402


def readonly_ddb(source, work):
    work.mkdir(parents=True, exist_ok=True)
    changed = work / source.name
    text = source.read_text(encoding="ascii")
    declaration = "segment _LDATA public class=DATA"
    group = "group DGROUP _LDATA _BSS"
    if text.count(declaration) != 1 or text.count(group) != 1:
        raise SystemExit("readonly-ddb: expected one writable DDB declaration")
    text = text.replace(declaration, "segment _LDATA public class=CODE")
    changed.write_text(text.replace(group, "group DGROUP _BSS"), encoding="ascii")
    return changed


def expect_readonly_rejection(image, check_header):
    try:
        check_header(image)
    except SystemExit as error:
        if str(error) != f"{image.name}: DDB object must be writable":
            raise
        print(f"readonly-ddb rejected: {error}", flush=True)
    else:
        raise SystemExit(f"{image.name}: accepted a read-only DDB")


def write_locator(work):
    """Write the locator constants of the model's fixture: the shell's declaration at
    offsets of the fixture's resident segment (the real header is checked against
    the built shell by scripts/rdcu-package.py)."""
    root = Path(__file__).resolve().parents[2]
    package = runpy.run_path(str(root / "scripts/rdcu-package.py"))
    values = {"OFFER": 0x200, "ACTIVE": 0x130, "ROUTE": 0x134, "SIS": 0x140, "PATH": 0x180,
              "RESIDENT_WORD": 0x300, "CB": 0x1200}
    work.mkdir(parents=True, exist_ok=True)
    (work / package["LOCATOR_FILE"]).write_bytes(package["locator_header"](values))


def layout_header(nasm, inc, package, work, contract, settings_count):
    work.mkdir(parents=True, exist_ok=True)
    names = ["RDHO_SIZE", "RDHO_PACKAGE_SIZE", "RDHO_MOUSE_SIZE", "RDHO_VERSION", "RDHO_SETTING_MAX"]
    expressions = names.copy()
    expressions[-1] = "RDCU_SET_COUNT"
    names.append("RDHO_DMA_KB * 1024")
    expressions.append("RDHO_DMA_BYTES")
    for line in inc.read_text(encoding="ascii").splitlines():
        match = re.match(r"struc (\w+)", line)
        if match:
            row = match[1]
            names.append(row + "_size")
            expressions.append(f"sizeof({row})")
        match = re.match(r"\.(\w+)\s+res", line)
        if match:
            names.append(row + "." + match[1])
            expressions.append(f"offsetof({row}, {match[1]})")
    asm = work / "holayout.asm"
    raw = work / "holayout.bin"
    asm.write_text(f'%include "{inc.as_posix()}"\n'
                   + f'%include "{(package / "rdcupkg.inc").as_posix()}"\n'
                   + "\n".join("dd " + n for n in names)
                   + "\ndb RDCU_PACKAGE_BYTES\n", encoding="ascii")
    assembled = altpar.run([nasm, "-f", "bin", f"-DRDCU_CONTRACT={contract}",
                f"-DRDHO_CORE_SETTING_COUNT={settings_count}", "-o", raw, asm],
               cwd=work, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    assembled.check_returncode()
    data = raw.read_bytes()
    package_at = 4 * len(names)
    constants = struct.unpack_from("<" + "I" * len(names), data)
    if constants[names.index("RDHO_SETTING_MAX")] != settings_count:
        raise ValueError("RDHO_SETTING_MAX must equal RDCU_SET_COUNT")
    stamp = data[package_at:]
    if len(stamp) != constants[1]:
        raise ValueError("NASM RDHO_PACKAGE_SIZE differs from package length")
    if constants[0] != constants[names.index("RDHO_BLOCK_size")]:
        raise ValueError("NASM RDHO_SIZE differs from RDHO_BLOCK_size")
    c_stamp = bytes(int(value, 16) for value in re.findall(
        r"0x([0-9a-f]{2})", (package / "rdcupkg.h").read_text(encoding="ascii")))
    if stamp != c_stamp:
        raise ValueError("C and NASM package bytes differ")
    checks = [f"typedef char layout_{i}[({expr} == {val}) ? 1 : -1];"
              for i, (expr, val) in enumerate(zip(expressions, constants))]
    checks.extend((
        "typedef char block_size[(sizeof(RDHO_BLOCK) == 168) ? 1 : -1];",
        "typedef char result_offset[(offsetof(RDHO_BLOCK, result) == 88) ? 1 : -1];",
        "typedef char tables_size[(sizeof(RDHO_TABLES) == 2484 + 12 * (RDCU_SET_COUNT - 8)) ? 1 : -1];",
        "typedef char pci_offset[(offsetof(RDHO_TABLES, pci) == 16) ? 1 : -1];",
        "typedef char settings_offset[(offsetof(RDHO_TABLES, settings) == 784) ? 1 : -1];",
        "typedef char units_offset[(offsetof(RDHO_TABLES, units) == 912 + 12 * (RDCU_SET_COUNT - 8)) ? 1 : -1];",
        "typedef char bios_offset[(offsetof(RDHO_TABLES, bios) == 1616 + 12 * (RDCU_SET_COUNT - 8)) ? 1 : -1];",
        "typedef char cds_offset[(offsetof(RDHO_TABLES, cds) == 1904 + 12 * (RDCU_SET_COUNT - 8)) ? 1 : -1];",
        "typedef char nvme_offset[(offsetof(RDHO_TABLES, nvme) == 2420 + 12 * (RDCU_SET_COUNT - 8)) ? 1 : -1];",
    ))
    (work / "holayout.h").write_text("\n".join(checks) + "\n", encoding="ascii")
    print(f"DOS/VxD layout: {len(checks)} C/NASM and design assertions", flush=True)


def layout_alterations(nasm, inc, package, work, jobs, contract, settings_count):
    altered = work / "layout-altered"
    altered.mkdir(exist_ok=True)
    source = inc.read_text(encoding="ascii")
    assembly = (package / "rdcupkg.inc").read_text(encoding="ascii")
    first_byte = re.search(r"0x[0-9a-f]{2}", assembly)[0]
    different_byte = f"0x{int(first_byte, 16) ^ 1:02x}"
    cases = (
        (re.sub(r"(?m)^(RDHO_SIZE\s+equ\s+).*", r"\g<1>1791", source), "wrong-block-size",
         "NASM RDHO_SIZE differs from RDHO_BLOCK_size"),
        (source.replace("RDHO_PACKAGE_SIZE equ 32", "RDHO_PACKAGE_SIZE equ 33"),
         "wrong-package-size", "NASM RDHO_PACKAGE_SIZE differs from package length"),
        (source, "wrong-package-byte", "C and NASM package bytes differ"),
    )
    cases += ((source.replace("%define RDHO_SETTING_MAX RDHO_CORE_SETTING_COUNT",
                              "%define RDHO_SETTING_MAX (RDHO_CORE_SETTING_COUNT - 1)"),
               "wrong-row-capacity", "RDHO_SETTING_MAX must equal RDCU_SET_COUNT"),)

    def one(item):
        text, name, expected = item
        folder = altered / name
        folder.mkdir(exist_ok=True)
        variant = folder / inc.name
        variant.write_text(text, encoding="ascii")
        (folder / "rdcupkg.h").write_bytes((package / "rdcupkg.h").read_bytes())
        if name == "wrong-package-byte":
            asm_stamp = assembly.replace(first_byte, different_byte, 1)
        else:
            asm_stamp = assembly
        (folder / "rdcupkg.inc").write_text(asm_stamp, encoding="ascii")
        try:
            layout_header(nasm, variant, folder, folder, contract, settings_count)
        except ValueError as error:
            if str(error) != expected:
                raise
            print(f"{name} rejected: {error}", flush=True)
        else:
            raise SystemExit(f"{name}: altered layout passed")

    return altpar.run_ordered(one, cases, jobs, suite="vxdalter layout", name=lambda item: item[1])


def build_model(wcl, host, model, source, mouse, work, target, exe_suffix, includes, package,
                defines=(), units=()):
    work.mkdir(parents=True, exist_ok=True)
    exe = work / ("vxdmodel" + exe_suffix)
    altpar.run(
        [wcl, "-q", "-bt=" + host, "-l=" + host, "-wx", "-we",
         "-dRDCU_VMM_TARGET=" + target, "-dRDCU_TEST_TARGET=" + target,
         "-dRDCU_WIN386_INPUT", "-dRDCU_POLL_CLASSES", *defines,
         "-i=" + str(source), *("-i=" + str(folder) for folder in includes),
         "-fi=" + str(package), "-fe=" + exe.name, str(model), str(mouse), *map(str, units)],
        cwd=work, check=True,
    )
    return exe


def matches_assertion(result, expected, line):
    diagnostic = re.fullmatch(r"(FAIL [^\n]+), line ([0-9]+): ([^\n]+)\n", result.stderr)
    return (result.returncode == 1 and not result.stdout and diagnostic is not None and
            f"{diagnostic[1]}, {diagnostic[3]}" == expected and int(diagnostic[2]) == line)


def check_diagnostics(model, alterations):
    # A case name can come from any caller or branch. Only assertion text
    # or an explicit ID identifies the source line independently of that path.
    literal = r'"(?:[^"\\]|\\.)*"|\'(?:[^\'\\]|\\.)*\''
    source = re.sub(r"^[ \t]*#[^\n]*(?:(?<=\\)\n[^\n]*)*",
                    lambda match: "\n" * match[0].count("\n"), model, flags=re.M)
    source = re.sub(r"(" + literal + r")|/\*.*?\*/|//[^\n]*",
                    lambda match: match[1] or " " + "\n" * match[0].count("\n"),
                    source, flags=re.S)
    checks = {}
    for match in re.finditer(r'\bCHECK\s*\((.*?)\)\s*;'
                             r'|\bCHECK_ID\s*\("([^"]+)",.*?\)\s*;'
                             r'|' + literal, source, re.S):
        if match[1] is None and match[2] is None:
            continue
        diagnostic = " ".join(match[1].split()) if match[1] is not None else match[2]
        # Watcom expands __LINE__ at the closing parenthesis of a macro call.
        end = match.start() + match[0].rfind(")")
        line = source.count("\n", 0, end) + 1
        checks.setdefault(diagnostic, []).append(line)

    expected_by = {}
    expected_lines = {}
    for name, old, new, expected in alterations:
        if expected in expected_by:
            other, previous_old, previous_new = expected_by[expected]
            if (old, new) != (previous_old, previous_new):
                raise SystemExit(f"{name} and {other} expect the same diagnostic: {expected}")
        expected_by[expected] = (name, old, new)
        diagnostic = expected.split(", ", 1)[1]
        lines = checks.get(diagnostic, [])
        if len(lines) != 1:
            raise SystemExit(f"{name}: expected one assertion for {diagnostic!r}, "
                             f"found {len(lines)} at lines {lines}; use a unique CHECK_ID")
        expected_lines[expected] = lines[0]
    return expected_lines


def probe_diagnostics():
    expected = "FAIL probe, value == 0"
    alteration = [("probe", "old", "new", expected)]
    source = 'test_case = "probe";\nCHECK(\n    value == 0);\n'
    line = check_diagnostics(source, alteration)[expected]
    if line != 3:
        raise SystemExit("diagnostic probe: expected closing line of multiline CHECK")
    for case, reported_line, matches in (("probe", line, True), ("probe", line + 1, False),
                                         ("other", line, False)):
        result = subprocess.CompletedProcess([], 1, "", f"FAIL {case}, line {reported_line}: value == 0\n")
        if matches_assertion(result, expected, line) != matches:
            raise SystemExit("diagnostic probe: incorrect case or line matching")
    transcript = f"FAIL probe, line {line}: value == 0\n"
    for code, stdout, stderr in (
        (0, "", transcript), (1, "unexpected output", transcript),
        (1, "", "prefix " + transcript), (1, "", transcript + "\n"),
        (1, "", transcript + "another diagnostic\n"),
    ):
        if matches_assertion(subprocess.CompletedProcess([], code, stdout, stderr), expected, line):
            raise SystemExit("diagnostic probe: accepted an unexpected transcript")
    duplicates = (
        (source + source, expected),
        (source + 'if (choice) { test_case = "probe"; } else { test_case = "other"; }\n'
                  'if (choice) { CHECK(value == 0); } else { return; }\n', expected),
        ('#define BAD_FIELD(label) do { test_case = label; check_invalid(); } while (0)\n'
         'void check_invalid(void) { CHECK(value == 0); }\n'
         'BAD_FIELD("probe");\n' + source, expected),
        ('CHECK(value == 0); CHECK(value == 0);\n', expected),
        ('CHECK_ID("pinned check", 1); CHECK_ID("pinned check", 0);\n',
         "FAIL probe, pinned check"),
    )
    for duplicate, diagnostic in duplicates:
        try:
            check_diagnostics(duplicate, [("probe", "old", "new", diagnostic)])
        except SystemExit as error:
            if "found 2 at lines" not in str(error):
                raise
        else:
            raise SystemExit("diagnostic probe: accepted a duplicated assertion")


def real_transfer_models(args, model, source, mouse, layout, includes, package, defines, jobs):
    transfer = source.with_name("rdcuvxfr.c")
    inputs = {path: path.read_text(encoding="ascii") for path in (transfer, source)}
    suffix = ".exe" if args.host == "nt" else ""
    includes = (*includes, model.parent / "transfer", args.core.resolve().parents[1] / "hostlib/vxd")
    defines = (*defines, "-dRDCU_REAL_TRANSFER", "-dRDCU_PART_CAMERA")
    alterations = (
        ("allow-bad-size", "(bytes != RDHO_DMA_BYTES && bytes != RDHO_DMA_DOCK_BYTES) || ", "",
         "FAIL real DMA size, size rejected before allocation"),
        ("allow-unaligned-dma", "        (phys & (PAGE_BYTES - 1)) ||\n        bytes", "        bytes",
         "FAIL real DMA alignment, unaligned address rejected before allocation"),
        ("a-dock-s-memory-that-ends-usb",
         "        if (own != extra) {", "        if (own == extra + 1) {",
         "FAIL real dock xHCI does not fit, the computer's own go on without the dock's memory"),
        ("a-dock-s-registers-that-end-usb", "        if (*lost && row.reserved[1]) {", "        if (*lost && 0) {",
         "FAIL real dock registers not put back, a dock's controller is left out alone, its memory access ended"),
        ("size-a-dock-with-no-memory", "        if (row.reserved[1] & RDCU_ROW_NOMEM)\n            continue;",
         "        if (row.reserved[1] & 0)\n            continue;",
         "FAIL real dock xHCI does not fit, nothing of a dock left without memory is sized"),
        ("ignore-heap-failure", "!heap_handle || !heap_lin", "!heap_lin",
         "FAIL real DMA heap failure, failed heap allocation bypasses mapping"),
        ("keep-declined-heap", "        rdcv_heap_drop();\n", "",
         "FAIL real DMA drop on decline, decline releases the fixed heap and range once"),
        ("ignore-dma-map-failure", "rdcv_dma_shape() != 1 || ", "",
         "FAIL real DMA map failure, failed DMA map is declined"),
        ("allow-heap-overlap", "rdcv_dma_overlaps(heap_lin, heap_bytes) ||\n        ", "",
         "FAIL real DMA overlap, DMA alias overlapping the heap is declined"),
        ("accept-ohci-io-bar", "(row.bar[0] & 1) || ", "",
         "FAIL real OHCI BAR rejection, OHCI I/O BAR is rejected before MMIO mapping"),
        ("accept-uhci-memory-bar", "!(row.bar[4] & 1) || ", "",
         "FAIL real UHCI BAR rejection, UHCI memory BAR is rejected"),
        ("decode-while-sizing", "rdcv_pci_write(bus, dev, fn, 4, command & ~3UL, 2);", "",
         "FAIL real DMA drop on decline, the register holds the pattern with the decode off"),
        ("leave-the-pattern", "    rdcv_pci_write(bus, dev, fn, 0x10, bar, 4);\n", "    (void)bar;\n",
         "FAIL real DMA drop on decline, the sizing puts the register and the decode back"),
        ("trust-the-address-put-back", "rdcv_pci_raw(bus, dev, fn, 0x10) != bar || ", "",
         "FAIL real address register lost, an address register that is not put back is told"),
        ("trust-the-command-put-back", " || rdcv_pci_read(bus, dev, fn, 4, 2) != command)", ")",
         "FAIL real command register lost, a command register that is not put back is told"),
        ("larger-on-a-small-machine", "rdcu_vmm_free_pages() < RDHO_HEAP_ROOM_PAGES", "0",
         "FAIL real DMA heap failure, the working memory holds each controller's core"),
        ("camera-size-left-out", "        return RDHO_HEAP_CAM_PAGES;", "        ;",
         "FAIL heap with camera, the working memory holds each controller's core"),
        ("camera-size-with-the-camera-left-out", "!(rdcu_offered.settings.ownership & RDHO_SW_NOCAM)", "1",
         "FAIL heap camera left out, the working memory holds each controller's core"),
        ("no-step-down", "if (size == RDHO_HEAP_PAGES)", "if (1)",
         "FAIL heap step down once, the working memory's size on this machine"),
        ("straight-to-the-least", "size > RDHO_HEAP_BIG_PAGES ? RDHO_HEAP_BIG_PAGES : RDHO_HEAP_PAGES",
         "RDHO_HEAP_PAGES", "FAIL heap step down once, the working memory holds each controller's core"),
        ("one-size-of-working-memory", "            pages += RDHO_HEAP_XHCI_PAGES;", "            ;",
         "FAIL real xHCI memory, the working memory holds each controller's core"),
        ("accept-a-small-window", "bytes < least[type] || ", "!least[type] || ",
         "FAIL real window size, a window smaller than the registers is rejected"),
        ("accept-a-high-window", " ||\n            ((row.bar[0] & 6) == 4 && row.bar[1])", "",
         "FAIL real 64-bit window above 4 GB, a window above 4 GB is rejected"),
        ("write-declined-to-stale-offer",
         "            if (pending_offer((const volatile RDCU_U8 *)memory, block, candidate.generation))",
         "            if (block->result.phase == RDHO_PENDING)",
         "FAIL real DMA failed stale probe, failed stale probe leaves offer Pending"),
    )
    alterations = tuple(("0x030A", *case) for case in alterations)
    expected_lines = check_diagnostics(model.read_text(encoding="ascii"),
                                      [case[1:] for case in alterations])
    work = layout / "real-transfer-0x030A"
    exe = build_model(args.wcl, args.host, model, source.parent, mouse, work, "0x030A",
                      suffix, includes, package, defines, (transfer,))
    altpar.run([str(exe)], cwd=work, check=True)

    def one(item):
        target, name, old, new, expected = item
        matches = [path for path, text in inputs.items() if text.count(old) == 1]
        if len(matches) != 1:
            raise SystemExit(f"{name}: expected one source match")
        path, = matches
        work = layout / ("real-transfer-" + target) / name
        work.mkdir(exist_ok=True)
        altered = work / path.name
        altered.write_text(inputs[path].replace(old, new), encoding="ascii", newline="\r\n")
        source_dir = work if path == source else source.parent
        unit = altered if path == transfer else transfer
        exe = build_model(args.wcl, args.host, model, source_dir, mouse, work, target,
                          suffix, includes, package, defines, (unit,))
        result = altpar.run([str(exe)], cwd=work, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, text=True)
        line = expected_lines[expected]
        if not matches_assertion(result, expected, line):
            raise SystemExit(f"{name}: expected {expected!r} at line {line}, got "
                             f"exit {result.returncode}: {result.stdout}{result.stderr}")
        print(f"{name} rejected: {result.stderr.strip()}", flush=True)

    return altpar.run_ordered(one, alterations, jobs, suite="vxdalter transfer",
                              name=lambda item: item[1])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wcl", required=True)
    parser.add_argument("--host", choices=("nt", "linux"), required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--core", type=Path, required=True)
    parser.add_argument("--package", type=Path, required=True)
    altpar.add_arguments(parser, default=1)
    parser.add_argument("--nasm", required=True)
    parser.add_argument("--transfer-test", action="store_true",
                        help="assemble the diagnostic transfer shell for the locator check")
    parser.add_argument("--snapshot-model", action="store_true",
                        help="build the model used by the DOS INIT settings test")
    args = parser.parse_args()
    jobs = altpar.jobs_from(args)
    if Path(args.nasm).is_file():
        args.nasm = str(Path(args.nasm).resolve())
    if Path(args.wcl).is_file():
        args.wcl = str(Path(args.wcl).resolve())

    model = Path(__file__).resolve().with_name("vxdmodel.c")
    source = model.parents[1].parent / "src/vxd/rdcuvxd.c"
    include = source.parents[1] / "include"
    mouse = source.parents[1] / "win386/rdcuvmou.c"
    layout = args.work.resolve()
    package_dir = args.package.resolve()
    inc = include / "rdcuho.inc"
    includes = (include, layout, source.parent, mouse.parent, include.parent / "dos",
                include.parent / "common", args.core.resolve())
    package = package_dir / "rdcupkg.h"
    host_header = (args.core / "rdcuhost.h").read_text(encoding="ascii")
    major, minor, settings_count = (
        int(re.search(rf"^#define\s+RDCU_{name}\s+(\d+)UL\b", host_header, re.M)[1])
        for name in ("CONTRACT_MAJOR", "CONTRACT_MINOR", "SET_COUNT"))
    contract = (major << 16) | minor
    write_locator(layout)
    if args.snapshot_model:
        layout_header(args.nasm, inc, package_dir, layout, contract, settings_count)
        suffix = ".exe" if args.host == "nt" else ""
        build_model(args.wcl, args.host, model, source.parent, mouse, layout,
                    "0x030A", suffix, includes, package)
        return 0
    originals = {path: path.read_text(encoding="ascii") for path in (source, mouse)}
    clear = "case SYS_CRITICAL_INIT:\n        ownership = RDCU_OFF;"
    target_test = "#if RDCU_VMM_TARGET == 0x0300\n    return version"
    alterations = (
        ("omit-pm-termination-teardown",
         "        rdcu_mouse_teardown(&rdcu_win386_mouse);",
         "        if (message != SYS_VM_TERMINATE) rdcu_mouse_teardown(&rdcu_win386_mouse);",
         "FAIL System VM termination retires the PM registration, !mouse->selector && mouse->generation == generation + 1"),
        ("omit-pm-exit-teardown",
         "        rdcu_mouse_teardown(&rdcu_win386_mouse);",
         "        if (message != SYSTEM_EXIT) rdcu_mouse_teardown(&rdcu_win386_mouse);",
         "FAIL System Exit retires the PM registration, !mouse->selector && mouse->generation == generation + 1"),
        ("swap-pm-client-registers",
         "(u16)client[CLIENT_ECX], (u16)client[CLIENT_EDX]",
         "(u16)client[CLIENT_EDX], (u16)client[CLIENT_ECX]",
         "FAIL PM registration takes selector from CX and offset from DX, mouse->selector == 0x87 && mouse->offset == 0x1234"),
        ("leave-pm-registration-ax",
         "        status = 0;",
         "        status = function == 1;",
         "FAIL PM registration clears AX while Running, pm_call(1, 1) == 0"),
        ("accept-pm-from-other-vm",
         "    if (!system_vm)\n        return 0;",
         "    if (!system_vm && ax != 1)\n        return 0;",
         "FAIL PM registration refused from another VM, pm_call(0, 1) == 1 && !mouse->selector"),
        ("drop-pm-running-gate",
         "if ((function != 1 || rdcu_mouse_input_open) &&\n        ",
         "if (",
         "FAIL PM registration refused while Off, Off rejects registration"),
        ("omit-pm-running-admission",
         "        rdcu_mouse_input_open = 1;",
         "        rdcu_mouse_input_open = 0;",
         "FAIL PM registration admitted while Running, rdcu_mouse_input_open"),
        ("leave-pm-open-at-termination",
         "        rdcu_mouse_input_open = 0;",
         "        if (message != SYS_VM_TERMINATE) rdcu_mouse_input_open = 0;",
         "FAIL PM registration refused after System VM termination, teardown rejects registration"),
        ("leave-pm-open-at-exit",
         "        rdcu_mouse_input_open = 0;",
         "        if (message != SYSTEM_EXIT) rdcu_mouse_input_open = 0;",
         "FAIL PM registration refused after System Exit, teardown rejects registration"),
        ("keep-unknown-pm-ax",
         "    u16 status = 1;",
         "    u16 status = function ? 1 : 0;",
         "FAIL PM unknown function returns failure, pm_call(1, 0) == 1"),
        ("reject-zero-base", "if (base >", "if (!base || base >",
         "FAIL zero VM base, dos_alias(0, DOS_LINEAR) == (volatile RDHO_BLOCK *)DOS_LINEAR"),
        ("omit-clear", clear, "case SYS_CRITICAL_INIT:",
         "FAIL VMM version, ownership == RDCU_OFF && version_calls == 0"),
        ("swap-target", target_test, "#if RDCU_VMM_TARGET == 0x030A\n    return version",
         "FAIL VMM version, version_matches(fake_vmm_version) == (cases[i].prepared_on == RDCU_TEST_TARGET)"),
        ("accept-package", "if (header->package[i] != rdcu_vxd_package[i])",
         "if (header->package[i] != rdcu_vxd_package[i] && i != RDHO_PACKAGE_SIZE - 1)",
         "FAIL stale package declined, only phase changes on stale package"),
        ("accept-wrong-offer-target", " ||\n            block->header.target != OFFER_TARGET",
         "", "FAIL wrong image for offer, only phase changes on wrong target"),
        ("accept-signature", "header->signature != RDHO_SIGNATURE ||", "0 ||",
         "FAIL signature, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-contract", "header->contract != RDCU_CONTRACT_VERSION ||", "0 ||",
         "FAIL contract, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-initial-result", "sizeof(block->result) - sizeof(block->result.generation)",
         "0", "FAIL nonzero initial result, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-short", "header->size != RDHO_SIZE ||", "0 ||",
         "FAIL size, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-version", "header->version != RDHO_VERSION ||", "0 ||",
         "FAIL version, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-wrong-resident-segment", "block->resident_segment != reference >> 16 ||",
         "(void)reference, 0 ||",
         "FAIL wrong resident segment, !valid_resident_extent(offer, DOS_REFERENCE + 0x10000UL, "
         "DOS_LINEAR)"),
        ("accept-missing-resident-mouse", "&&\n           resident_contains(base, bytes, ((RDCU_U32)mouse->segment << 4) +\n                             mouse->offset, RDHO_MOUSE_SIZE)",
         "&& ((void)mouse, 1)",
         "FAIL extent misses resident mouse, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-extent-beyond-limit", "base >= RDHO_HIGH || bytes > RDHO_HIGH - base",
         "0", "FAIL extent beyond 1 MB, !valid_resident_extent(offer, 0xFFFF0000UL, 0xFFFF0UL)"),
        ("accept-stale-active", "sis_read(memory + origin + RDCU_LOC_ACTIVE, 4) == generation",
         "((void)memory, (void)origin, generation != 0)",
         "FAIL stale active generation, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-stale", "block->result.generation != header->generation", "0",
         "FAIL stale result generation, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-revoked", "header->state != RDHO_OFFERED ||", "0 ||",
         "FAIL revoked generation, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-mouse-overlap", "(linear < offer_linear + offer_size && end > offer_linear) ||",
         "((void)offer_linear, (void)offer_size, 0) ||", "FAIL mouse overlaps start of offer, ownership == RDCU_OFF && exec_inits == 0"),
        ("publish-wrong-mouse-alias", "(dos_base + linear);", "(dos_base + linear + 1);",
         "FAIL Device_Init retains the validated mouse alias and generation, mouse_offer.phase == OFFER_PREPARED && mouse_offer.resident == resident &&"
         " mouse_offer.generation == 55 && !mouse_offer.route.block && resident->dx == 5"),
        ("skip-mouse-withdrawal", "        rdcu_mouse_offer_revoke(&mouse_offer);",
         "        if (message != SYS_VM_TERMINATE) rdcu_mouse_offer_revoke(&mouse_offer);",
         "FAIL System VM withdrawal revokes the mouse offer, mouse_offer.phase == OFFER_PENDING && !mouse_offer.resident &&"
         " !mouse_offer.generation && !mouse_offer.route.block && !mouse_offer.route.generation && !resident->dx"),
        ("skip-mouse-system-exit", "        rdcu_mouse_offer_revoke(&mouse_offer);",
         "        if (message != SYSTEM_EXIT) rdcu_mouse_offer_revoke(&mouse_offer);",
         "FAIL System exit revokes the mouse offer, mouse_offer.phase == OFFER_PENDING && !mouse_offer.resident &&"
         " !mouse_offer.generation && !mouse_offer.route.block && !mouse_offer.route.generation && !resident->dx"),
        ("accept-pci-rows-without-mechanism", "(!mechanism && (count || last_bus))",
         "(!mechanism && last_bus)",
         "FAIL PCI rows without mechanism #1, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-duplicate-pci-bdf", "if (rdcu_offered.pci[j].bdf == bdf)\n                return 0;",
         "if (rdcu_offered.pci[j].bdf == bdf)\n                break;",
         "FAIL duplicate PCI BDF, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-pci-disposition", "row->disposition > RDHO_CANDIDATE ||", "0 ||",
         "FAIL PCI disposition, ownership == RDCU_OFF && exec_inits == 0"),
        ("candidate-without-win", "!(rdcu_offered.settings.ownership & RDHO_SW_WIN)", "0",
         "FAIL PCI candidate without /WIN, ownership == RDCU_OFF && exec_inits == 0"),
        ("ignore-eligible-type-exclusion", "(rdcu_offered.settings.opts & (RDHO_OPT_NOUHCI >> type))",
         "0", "FAIL eligible PCI type disabled, ownership == RDCU_OFF && exec_inits == 0"),
        ("eligible-left-off", "return disposition == RDHO_RELEASED || disposition == RDHO_CANDIDATE;",
         "return disposition != RDHO_EXCLUDED && disposition <= RDHO_CANDIDATE;",
         "FAIL PCI eligibility, !pci_eligible(RDHO_LEFT_OFF)"),
        ("eligible-excluded", "return disposition == RDHO_RELEASED || disposition == RDHO_CANDIDATE;",
         "return disposition != RDHO_LEFT_OFF && disposition <= RDHO_CANDIDATE;",
         "FAIL PCI eligibility, !pci_eligible(RDHO_EXCLUDED)"),
        ("ignore-pci-candidates", "disposition == RDHO_RELEASED || disposition == RDHO_CANDIDATE",
         "disposition == RDHO_RELEASED", "FAIL PCI eligibility, pci_eligible(RDHO_CANDIDATE)"),
        ("ignore-released-pci", "disposition == RDHO_RELEASED || disposition == RDHO_CANDIDATE",
         "disposition == RDHO_CANDIDATE", "FAIL PCI eligibility, pci_eligible(RDHO_RELEASED)"),
        ("skip-pci-tail",
         "all_zero(rdcu_offered.pci + count, (RDHO_PCI_MAX - count) * sizeof(RDHO_PCI))",
         "1", "FAIL first unused PCI row, ownership == RDCU_OFF && exec_inits == 0"),
        ("skip-pci-type-class", "class_code != RDHO_PCI_CLASS(type) ||", "!class_code ||",
         "FAIL PCI type/class mismatch, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-pci-bus-beyond-limit", "(bdf >> 8) > last_bus ||", "(bdf >> 8) > last_bus + 1 ||",
         "FAIL PCI bus beyond last bus, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-duplicate-letter", "unit->letter != first + i ||", "0 ||",
         "FAIL DOS unit order, ownership == RDCU_OFF && exec_inits == 0"),
        ("skip-first-unused-unit",
         "all_zero(rdcu_offered.units + count, (RDHO_UNIT_MAX - count) * sizeof(RDHO_UNIT))",
         "count >= RDHO_UNIT_MAX - 1 ||\n"
         "        all_zero(rdcu_offered.units + count + 1, (RDHO_UNIT_MAX - count - 1) * sizeof(RDHO_UNIT))",
         "FAIL first unused DOS unit row, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-zero-bios-heads",
         "(!disk->heads && (disk->cylinders || disk->sectors_per_track)) ||",
         "0 ||", "FAIL zero BIOS heads with cylinders, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-duplicate-bios-drive", "drive <= previous ||", "drive < previous ||",
         "FAIL duplicate BIOS drive, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-settings-version", "settings->version != RDCU_SET_TABLE_VERSION ||", "0 ||",
         "FAIL settings version, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-short-settings", "count != RDCU_SET_COUNT", "count > RDCU_SET_COUNT",
         "FAIL short settings table, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-extra-settings", "count != RDCU_SET_COUNT || count > RDHO_SETTING_MAX",
         "count < RDCU_SET_COUNT", "FAIL extra settings rows, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-suppressed-vxd", "(settings->ownership & ~((RDCU_U32)RDHO_SW_OFFER)) ||",
         "0 ||", "FAIL suppressed VxD, ownership == RDCU_OFF && exec_inits == 0"),
        ("skip-settings-reserved", "!all_zero(settings->reserved, sizeof(settings->reserved))",
         "0", "FAIL settings reserved, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-gapped-settings-ids", "id != i ||", "id < i ||",
         "FAIL gapped settings IDs, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-duplicate-settings-id", "id != i ||", "id > i ||",
         "FAIL duplicate settings ID, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-unordered-settings-ids", "id != i ||", "id >= count ||",
         "FAIL out of order settings IDs, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-settings-state", "state != rdho_setting_state(id, settings->opts)",
         "state <= RDHO_SETTING_EXCLUDED && state != rdho_setting_state(id, settings->opts)",
         "FAIL settings state out of range, ownership == RDCU_OFF && exec_inits == 0"),
        ("ignore-setting-type-exclusion", "state != rdho_setting_state(id, settings->opts)",
         "state != rdho_setting_state(id, 0)",
         "FAIL excluded setting marked applicable, ownership == RDCU_OFF && exec_inits == 0"),
        ("allow-disabled-left-off", " || row->disposition == RDHO_LEFT_OFF) &&",
         ") &&", "FAIL left-off PCI type disabled, ownership == RDCU_OFF && exec_inits == 0"),
        ("ignore-settings-log-level", "value != settings->log_level",
         "0", "FAIL settings debug level disagrees, ownership == RDCU_OFF && exec_inits == 0"),
        ("ignore-settings-log-level-bound", "value > 4",
         "0", "FAIL settings debug level above range, ownership == RDCU_OFF && exec_inits == 0"),
        ("ignore-settings-multi-tt", "id == RDCU_SET_HUB_MULTI_TT && value != !!(settings->ownership & RDHO_SW_MULTITT)",
         "0", "FAIL settings multi-TT disagrees, ownership == RDCU_OFF && exec_inits == 0"),
        ("ignore-settings-smbus-last-bus", "value != block->header.last_bus", "0",
         "FAIL settings SMBus last bus disagrees, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-replay", "!all_zero(&block->result.phase,",
         "block->result.phase != RDHO_PREPARED && !all_zero(&block->result.phase,",
         "FAIL replayed generation, ownership == RDCU_OFF && exec_inits == 0"),
    )
    startup = (
        ("accept_startup_failure",
         "            !package_matches(&block->header) ||\n"
         "            !rdcu_vm_valid_startup((const volatile RDCU_U8 *)memory, block,\n"
         "                                   startup_reference)) {",
         "            !package_matches(&block->header)) {",
         "FAIL startup SIS version, startup declined with nothing else written"),
        ("skip_startup_origin",
         "    if ((reference & 0xFFFFUL) != RDCU_LOC_OFFER)\n        return 0;\n", "",
         "FAIL startup wrong offer origin, startup declined with nothing else written"),
        ("skip_startup_path",
         "sis_read(entry + SIS_FILE, 4) == (segment | RDCU_LOC_PATH) &&\n           ", "(segment | 1) && ",
         "FAIL startup SIS path offset, startup declined with nothing else written"),
        ("skip_startup_reference", " && sis_read(entry + SIS_REF, 4) == reference", "",
         "FAIL startup SIS reference, startup declined with nothing else written"),
        ("accept_startup_list", " &&\n           sis_read(entry + SIS_LIST, 4) == 0", "",
         "FAIL startup instance list, startup declined with nothing else written"),
        ("omit_startup_own_span", "span_disjoint(mouse, own) && ", "",
         "FAIL startup mouse over SIS, startup declined with nothing else written"),
        ("omit_startup_shared_words",
         "    own.linear = origin + RDCU_LOC_ACTIVE;      /* the shared words, then the structure */\n"
         "    own.bytes = RDCU_LOC_SIS + SIS_BYTES - RDCU_LOC_ACTIVE;",
         "    own.linear = origin + RDCU_LOC_SIS;\n    own.bytes = SIS_BYTES;",
         "FAIL startup mouse over shared words, startup declined with nothing else written"),
        ("omit_startup_path_span", "span_disjoint(mouse, path) &&\n           ", "",
         "FAIL startup mouse over path, startup declined with nothing else written"),
        ("path-outside-extent",
         "           resident_contains(origin, block->resident_bytes, path.linear, path.bytes) &&\n", "",
         "FAIL startup declaration inside the resident extent, path exceeds resident extent"),
    )
    tables = (
        ("accept-absent-tables", " || !block->tables_phys ||", " ||",
         "FAIL tables absent, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-tables-past-4gb", "block->tables_phys > 0xFFFFFFFFUL - sizeof(rdcu_offered)", "0",
         "FAIL tables past 4 GB, ownership == RDCU_OFF && exec_inits == 0"),
        ("leave-an-unmapped-offer-pending", "        return -1;\n    from", "        return 0;\n    from",
         "FAIL tables not mapped, startup declined with nothing else written"),
        ("accept-tables-size", "block->tables_bytes != sizeof(rdcu_offered) || ", "",
         "FAIL tables of another size, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-tables-signature", "rdcu_offered.signature == RDHO_TABLES_SIGNATURE &&\n           ", "",
         "FAIL tables signature, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-tables-own-size", "rdcu_offered.size == sizeof(rdcu_offered) && ", "",
         "FAIL tables own size, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-tables-version", " && rdcu_offered.version == RDHO_VERSION &&", " &&",
         "FAIL tables version, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-stale-tables", "rdcu_offered.generation == block->header.generation && ", "",
         "FAIL tables of an earlier offer, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-any-marks", "if (lost->word)", "if (0 && lost->word)",
         "FAIL marks already told back, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-tables-reserved", "!rdcu_offered.reserved &&\n           ", "",
         "FAIL tables reserved, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-missing-eligible-row", "eligible != block->eligible", "block->eligible & ~eligible",
         "FAIL eligible row missing in the header, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-extra-eligible-row", "eligible != block->eligible", "eligible & ~block->eligible",
         "FAIL row not eligible in the header, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-cd-flag", "drive->present > 1 || ", "",
         "FAIL CD drive flag, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-cd-reserved", "!all_zero(drive->reserved, sizeof(drive->reserved)) ||\n            ", "",
         "FAIL CD drive reserved bytes, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-cd-row-without-a-drive", " ||\n            (!drive->present && !all_zero(drive, sizeof(*drive)))", "",
         "FAIL CD unit with a drive's identity and none, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-irq-line", "RDHO_SW_IRQ) : row->irq_line != 0))", "RDHO_SW_IRQ) : 0))",
         "FAIL PCI IRQ line without ownership, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-irq-owner", "            row->irq_owner > RDHO_IRQ_EXCLUSIVE ||\n", "",
         "FAIL PCI IRQ owner, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-any-irq-line", "!rdho_irq_line_valid(row->irq_line) ||\n                              ", "",
         "FAIL PCI IRQ line DOS cannot admit, ownership == RDCU_OFF && exec_inits == 0"),
        ("accept-line-without-irq", " ||\n                              !(rdcu_offered.settings.ownership & RDHO_SW_IRQ)", "",
         "FAIL PCI IRQ line without /IRQ, ownership == RDCU_OFF && exec_inits == 0"),
        ("ignore-preparation-failure", "        taken = rdcu_transfer_prepare(block);\n        if (taken <= 0) {",
         "        taken = rdcu_transfer_prepare(block);\n        if (taken < 0) {", "FAIL controllers not prepared, failed preparation declines"),
        ("lost-registers-unsaid", "                if (taken < 0) ", "                if (taken > 0) ",
         "FAIL PCI registers lost in the preparation, the lost registers are told to DOS"),
        ("ignore-stale-preparation", "active_offer(memory, block, generation)", "memory != 0",
         "FAIL stale generation during the preparation, stale preparation leaves Pending and drops the pool"),
        ("skip-disk-preparation",
         "        if (!rdcu_vdisk_prepare(block, (void *)(memory + ((startup_reference >> 16) << 4) + RDCU_LOC_CB),\n"
         "                                ((startup_reference >> 16) << 4) + RDCU_LOC_CB))", "        if (!memory)",
         "FAIL Windows session, input and disks prepared once"),
        ("skip-live-start", "            rdcu_run_open();\n", "",
         "FAIL Windows session, controllers, disks and input start at Init_Complete"),
        ("skip-ended-vm", "        rdcu_vdisk_vm_gone(vm);", "        (void)vm;",
         "FAIL Windows session, an ended VM is named to the disks"),
        ("fatal-ordered-end", "if (message == SYS_VM_TERMINATE)\n            rdcu_poll_exit();",
         "if (message == SYSTEM_EXIT)\n            rdcu_poll_exit();",
         "FAIL Windows session, the ordered end stops input first"),
    )
    alterations += startup
    probe_diagnostics()
    transfer_defines = ("-dRDCU_TEST_TRANSFER",) if args.transfer_test else ()
    alterations += tables
    expected_lines = check_diagnostics(model.read_text(encoding="ascii"), alterations)
    layout_header(args.nasm, inc, package_dir, layout, contract, settings_count)
    layout_rcs = layout_alterations(args.nasm, inc, package_dir, layout, jobs, contract, settings_count)
    if layout_rcs is None:
        return 130
    targets = ("0x0300", "0x030A")
    suffix = ".exe" if args.host == "nt" else ""
    for target in targets:
        work = layout / target
        exe = build_model(args.wcl, args.host, model, source.parent, mouse, work, target, suffix, includes, package, defines=transfer_defines)
        altpar.run([str(exe)], cwd=work, check=True)

    # The built shell's own declaration against the validator, at the real header's offsets.
    shell = layout / "RDCUDOS.SYS"
    api = os.environ.get("RDCU_API_V09") or "1"
    package_module = runpy.run_path(str(Path(__file__).resolve().parents[2] / "scripts/rdcu-package.py"))
    diagnostic = package_module["TRANSFER_SHELL_FLAGS"] if args.transfer_test else ()
    altpar.run([args.nasm, "-f", "bin", *diagnostic, f"-I{include.parent / 'dos'}/", f"-I{include}/",
                f"-I{package_dir}/", f"-DRDCU_CONTRACT={contract}", f"-DRDCU_API_V09={api}",
                f"-DRDHO_CORE_SETTING_COUNT={settings_count}", "-o", str(shell), str(include.parent / "dos/rdcudos.asm")], check=True)
    shell_symbols = package_module["locator_values"](
        args.nasm, contract, settings_count, package_dir,
        symbols=(("MOUSE", "mq_flags"), ("RESIDENT_WORD", "ho_res_bytes")),
        transfer_test=args.transfer_test)
    for target in targets:
        work = layout / (target + "-shell")
        exe = build_model(args.wcl, args.host, model, source.parent, mouse, work, target, suffix,
                          (package_dir, *includes), package, defines=("-dRDCU_REAL_SHELL", *transfer_defines))
        altpar.run([str(exe), str(shell), str(shell_symbols["MOUSE"]),
                    str(shell_symbols["RESIDENT_WORD"] + 2)], cwd=work, check=True)

    def one(item):
        target, (name, olds, news, expected) = item
        olds = olds if isinstance(olds, tuple) else (olds,)
        news = news if isinstance(news, tuple) else (news,)
        matches = [path for path, text in originals.items()
                   if all(text.count(old) == 1 for old in olds)]
        if len(matches) != 1:
            raise SystemExit(f"{name}: expected one source match")
        path, = matches
        folder = layout / target / name
        folder.mkdir(exist_ok=True)
        altered = folder / path.name
        text = originals[path]
        for old, new in zip(olds, news):
            text = text.replace(old, new)
        altered.write_text(text, encoding="ascii", newline="\r\n")
        source_dir = folder if path == source else source.parent
        mouse_unit = altered if path == mouse else mouse
        exe = build_model(args.wcl, args.host, model, source_dir, mouse_unit, folder,
                          target, suffix, includes, package, defines=transfer_defines)
        result = altpar.run([str(exe)], cwd=folder, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, text=True)
        line = expected_lines[expected]
        if not matches_assertion(result, expected, line):
            raise SystemExit(f"{target} {name}: expected {expected!r} at line {line}, got "
                             f"exit {result.returncode}: {result.stdout}{result.stderr}")
        print(f"{target} {name} rejected: {result.stderr.strip()}", flush=True)

    # The two targets differ in the version and the offer they take, and in nothing else here.
    win30 = {"swap-target", "accept-wrong-offer-target", "ignore-preparation-failure"}
    items = [(target, alt) for target in targets for alt in alterations
             if target == "0x030A" or alt[0] in win30]
    rcs = altpar.run_ordered(one, items, jobs, suite="vxdalter",
                             name=lambda item: f"{item[0]} {item[1][0]}")
    if rcs is None:
        return 130
    transfer_rcs = real_transfer_models(args, model, source, mouse, layout, includes,
                                        package, transfer_defines, jobs)
    if transfer_rcs is None:
        return 130
    results = rcs + layout_rcs + transfer_rcs
    print(f"vxdalter: {len(results)} altered copies, {sum(results)} not rejected")
    return 1 if any(results) else 0


if __name__ == "__main__":
    sys.exit(main())
