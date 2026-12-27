#!/usr/bin/env python3
"""Check the DOS INI table, callers and generated files (design record 0050)."""

import argparse
import runpy
from types import SimpleNamespace
from pathlib import Path
import re
import subprocess
import sys

HERE = Path(__file__).resolve().parent


def load(name):
    # The builds use isolated mode, so load these sibling scripts by path.
    return SimpleNamespace(**runpy.run_path(str(HERE / (name + ".py"))))


gen = load("gen-ini-template")
settings = load("check-settings")

CLASS_SOURCES = (
    "src/basic/hid/rdcuhdco.c",
    "src/basic/hid/rdcuhdrp.c",
    "src/basic/hid/rdcuhdtp.c",
    "src/basic/storage/rdcumsco.c",  # included by rdcumscw.c
    "src/basic/storage/rdcumssl.c",
    "src/basic/storage/rdcumssv.c",
    "src/basic/uas/rdcuasxp.c",  # included by rdcuuasx.c
    "src/basic/uas/rdcuasiu.c",
    "src/basic/uas/rdcuasdc.c",
    "src/basic/uas/rdcuasmu.c",
    "src/basic/uas/rdcuasrp.c",
    "src/basic/cdrom/rdcucdco.c",
    "src/basic/cdrom/rdcucdmc.c",
    "src/basic/cdrom/rdcuomc.c",
    "src/class/serial/rdcusrac.c",
    "src/class/serial/rdcusrch.c",
    "src/class/serial/rdcusrcl.c",
    "src/class/serial/rdcusrpt.c",
)

# The contract setting previously used this name in check-settings' host list.
HOST_ALIASES = {"RdcUsbXhciCommandTimeout": "RdcUsbXhciCommandTimeoutMs"}
# The RTC parser treats the earlier spelling like the bare switch.
SWITCH_ALIASES = {"/RTC:A": "/RTC"}


def class_names(local, external):
    call = r'\b(?:OsGetConfig|RdcuClChSetting)\s*\(\s*"(RdcUsb\w+)"'
    result = set()
    for path, source in list(local.items()) + list(external.items()):
        if not path.endswith(".c"):
            continue
        code = settings.c_code(source)
        result.update(re.findall(call, code))
        for table in re.findall(r"\bRDCUCL_SETTING\s+\w+\s*\[[^\]]*\]\s*=\s*\{(.*?)\};",
                                code, re.S):
            result.update(re.findall(r'\{\s*"(RdcUsb\w+)"\s*,', table))
    # These entries are for the Windows front ends. DOS assigns COM
    # numbers through /COM and has no UAS piece-size policy read.
    result.difference_update(("RdcUsbUasMaxPieceKB", "RdcUsbSerialMinPort"))
    return result


def coverage(rows, local, external):
    problems = []
    switches = settings.switches_of(local, problems)
    names = settings.host_names(local, problems) | class_names(local, external)
    mappings = {}
    for row in gen.accepted(rows):
        if row.switches == "-":
            continue
        for switch in row.switches.split(","):
            if switch in mappings or switch in gen.NO_KEY:
                problems.append("switch mapped twice: " + switch)
            mappings[switch] = row.name
    for alias, canonical in SWITCH_ALIASES.items():
        if canonical in switches and "`%s`" % alias in local.get(gen.SWITCH_DOC, ""):
            switches[alias] = switches[canonical]
    for switch in sorted(switches.keys() - mappings.keys() - gen.NO_KEY):
        problems.append("switch has no key: " + switch)
    for switch in sorted(mappings.keys() - switches.keys()):
        problems.append("key maps to an unread switch: " + switch)
    available = {row.name for row in rows}
    for name in sorted(names):
        if HOST_ALIASES.get(name, name) not in available:
            problems.append("setting has no row: " + name)
    return problems


def ownership(rows, asm, image):
    shell_keys = asm.partition("rdcu_ini_keys:")[2].partition("rdcu_ini_keys_end:")[0]
    shell = set(re.findall(r"^    dw (rdcu_ini_\w+)_name, \w+_recipe, \w+_ID$", shell_keys, re.M))
    image_keys = image.partition("#define RDCU_INI_PARSE_TABLE(X)")[2].partition("\n\n")[0]
    constants = dict(re.findall(r"^#define (RDCU_INI_\w+_PASS) ([12])UL\b", image, re.M))
    passes = {name: constants.get(symbol) for name, symbol in
              re.findall(r'^    X\("(RdcUsb\w+)", (RDCU_INI_\w+_PASS),', image_keys, re.M)}
    errors = []
    for row in gen.accepted(rows):
        early = row.owner == "1"
        if ((gen.symbol(row).lower() in shell) != (early and row.spelling != "-") or
                passes.get(row.name) != row.owner):
            errors.append("settings owner differs: " + row.name)
    return errors


def drift(expected, actual):
    return ["generated file differs: " + path for path, data in expected.items()
            if actual.get(path) != data]


def pool_bounds(rows, init, docs):
    errors = []
    definitions = re.findall(r"^[ \t]*RDCU_POOL_MAX\b[^;\n]*", init, re.M)
    if len(definitions) != 1 or not re.fullmatch(
            r"\s*RDCU_POOL_MAX[ \t]+equ[ \t]+RDCU_INI_DOSPOOLKB_MAX\s*", definitions[0]):
        errors.append("rdcuinit.inc must define RDCU_POOL_MAX from RDCU_INI_DOSPOOLKB_MAX")
    pool = next((row for row in rows if row.name == "RdcUsbDosPoolKB"), None)
    if pool is None:
        return errors + ["missing RdcUsbDosPoolKB key row"]

    bounds = gen.limits(pool)
    switches = re.findall(r"^\| \x60/POOL:n\x60 \|([^|]*)\|", docs[gen.SWITCH_DOC], re.M)
    ranges = re.findall(r"\b\d+ to \d+\b", switches[0]) if len(switches) == 1 else []
    if not ranges or any(value != bounds for value in ranges):
        errors.append(gen.SWITCH_DOC + " must show /POOL:n range " + bounds)
    ranges = re.findall(r"^\| \x60RdcUsbDosPoolKB\x60 \|[^|]*\| ([^|]+) \|",
                        docs[gen.SETTINGS_DOC], re.M)
    if ranges != [bounds]:
        errors.append(gen.SETTINGS_DOC + " must show RdcUsbDosPoolKB range " + bounds)
    return errors


def self_test():
    core = {gen.CORE_HEADER: """
#define RDCU_SET_TABLE_VERSION 1UL
#define RDCU_SET_DEBUG_LEVEL 0UL
#define RDCU_SET_DEBUG_LEVEL_DEFAULT 2UL
#define RDCU_SET_COUNT 1UL
"""}
    table = ("RdcUsbDebugLevel|number|-|-|-|/D|-|RDCU_SET_DEBUG_LEVEL|Log|-|1|Sets the log level.\n"
             "RdcUsbDosQuiet|flag|0|1|0|/Q|/Q|-|Log|-|1|Suppresses startup messages.\n")
    docs = {gen.SETTINGS_DOC: "<!-- BEGIN GENERATED KEYS -->\n<!-- END GENERATED KEYS -->\n",
            gen.SWITCH_DOC: "| `/D` | Debug |\n| `/Q` | Quiet |\n"}
    rows = gen.parse_rows(table, core)
    expected = gen.outputs(rows, core, docs)
    asm = expected["src/dos/rdcuikey.inc"].decode("ascii").replace("\r\n", "\n")
    image = expected["src/dos/rdcuikey.h"].decode("ascii").replace("\r\n", "\n")
    if ownership(rows, asm, image):
        raise ValueError("self-test rejected matching owners")
    wrong = image.replace("#define RDCU_INI_DOSQUIET_PASS 1", "#define RDCU_INI_DOSQUIET_PASS 2")
    if ownership(rows, asm, wrong) != ["settings owner differs: RdcUsbDosQuiet"]:
        raise ValueError("self-test missed a key with two owners")
    if drift(expected, expected):
        raise ValueError("self-test rejected matching generation")
    try:
        gen.parse_rows(table.splitlines()[1], core)
    except ValueError as error:
        if "missing contract rows" not in str(error):
            raise
    else:
        raise ValueError("self-test missed a removed key")

    pool_rows = gen.parse_rows(table +
                              "RdcUsbDosPoolKB|number|1536|6720|3840|/POOL:n|/POOL:{n}|-"
                              "|Memory|clamp|1|Reserves memory.\n", core)
    init = "RDCU_POOL_MAX equ RDCU_INI_DOSPOOLKB_MAX ; pool limit\n"
    pool_docs = {gen.SWITCH_DOC: "| \x60/POOL:n\x60 | 1536 to 6720; outside 1536 to 6720 is clamped. |\n",
                 gen.SETTINGS_DOC: gen.settings_doc(pool_rows, docs[gen.SETTINGS_DOC])}
    if pool_bounds(pool_rows, init, pool_docs):
        raise ValueError("self-test rejected matching pool bounds")
    literal = init.replace("RDCU_INI_DOSPOOLKB_MAX", "6720")
    if len(pool_bounds(pool_rows, literal, pool_docs)) != 1:
        raise ValueError("self-test missed a literal pool maximum")
    for path in pool_docs:
        wrong_docs = dict(pool_docs)
        wrong_docs[path] = wrong_docs[path].replace("6720", "6912", 1)
        errors = pool_bounds(pool_rows, init, wrong_docs)
        if len(errors) != 1 or not errors[0].startswith(path):
            raise ValueError("self-test missed a stale pool range in " + path)

    # Exercise the real switch extractor with a small pair of parsers.
    local = {
        settings.ASM_PARSER: ("optab:\n    db 'D', 0\n    dd 1\n    dd 0\n"
                              "parse_cmdline:\n    les si, [cmdline]\n    ret\n"),
        settings.INIT_PARSER: "rdcu_switches:\n    les si, [cmdline]\n    ; switch: /Q\n    cmp al, 'Q'\n    ret\n",
    }
    if coverage(rows, local, {}):
        raise ValueError("self-test rejected complete switch coverage: %s" % coverage(rows, local, {}))
    if "switch has no key: /Q" not in coverage(rows[:1], local, {}):
        raise ValueError("self-test missed a switch without a key")
    external = {"driver.c": 'static RDCUCL_SETTING table[] = { { "RdcUsbNew", 0, 0, 1 } };'}
    if "setting has no row: RdcUsbNew" not in coverage(rows, local, external):
        raise ValueError("self-test missed a class setting")
    stale = dict(expected)
    stale[gen.TEMPLATE] += b"; stale\r\n"
    if drift(expected, stale) != ["generated file differs: " + gen.TEMPLATE]:
        raise ValueError("self-test missed a stale template")
    changed = {gen.CORE_HEADER: core[gen.CORE_HEADER].replace("_DEFAULT 2UL", "_DEFAULT 3UL")}
    changed_outputs = gen.outputs(gen.parse_rows(table, changed), changed, docs)
    if "generated file differs: " + gen.TEMPLATE not in drift(changed_outputs, expected):
        raise ValueError("self-test missed a changed default")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--core", metavar="DIR")
    parser.add_argument("--class-dir", metavar="DIR")
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--shipping-only", action="store_true",
                        help="skip the old test template when the build will regenerate it")
    args = parser.parse_args()
    try:
        self_test()
        if args.self_test:
            print("OK: DOS INI drift check self-test")
            return 0
        root = gen.ROOT
        core = gen.read_core(args.core)
        rows = gen.parse_rows((root / gen.KEYS).read_text(encoding="ascii"), core)
        local = settings.read_tree(str(root))
        tree = gen.source_dir("rdc-usb-function-drivers", "RDCU_CLASS",
                              CLASS_SOURCES[0], args.class_dir)
        external = gen.pinned_source(tree, "class", CLASS_SOURCES)
        problems = coverage(rows, local, external)
        docs = {path: local[path].replace("\r\n", "\n")
                for path in (gen.SETTINGS_DOC, gen.SWITCH_DOC)}
        problems.extend(pool_bounds(rows, local[settings.INIT_PARSER].replace("\r\n", "\n"), docs))
        expected = gen.outputs(rows, core, docs)
        actual = {path: (root / path).read_bytes() for path in expected if (root / path).is_file()}
        problems.extend(drift(expected, actual))
        problems.extend(ownership(rows, *(
            actual.get(path, b"").decode("ascii").replace("\r\n", "\n")
            for path in ("src/dos/rdcuikey.inc", "src/dos/rdcuikey.h"))))
        test_data = gen.template(rows, test=True)
        test_path = root / gen.TEST_TEMPLATE
        if not args.shipping_only and test_path.is_file():
            problems.extend(drift({gen.TEST_TEMPLATE: test_data},
                                  {gen.TEST_TEMPLATE: test_path.read_bytes()}))
        if problems:
            raise ValueError("\n  ".join(problems))
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
        print("DOS INI drift check: %s" % error, file=sys.stderr)
        return 1
    print("OK: DOS INI key coverage and generated files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
