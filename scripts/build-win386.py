"""Build and check the two Windows 3.x VxDs (record 0010)."""

import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import contextlib
import hashlib
import os
import re
import shutil
import runpy
import struct
from pathlib import Path
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parent.parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tests"))
import altpar  # noqa: E402

PACKAGE = runpy.run_path(str(ROOT / "scripts/rdcu-package.py"))
PIN_PATHS = PACKAGE["PIN_PATHS"]
read_pin = PACKAGE["read_pin"]
verify_inputs = PACKAGE["verify_inputs"]

PYTHON = [sys.executable, "-I", "-B"]
CLASS_PATHS = ("src/include", "src/common", "src/basic/hid", "src/basic/storage", "src/basic/uas",
               "src/basic/cdrom")
CLASS_UNITS = (
    "src/common/rdcuclut.c", "src/common/rdcuclsx.c", "src/common/rdcuscmd.c",
    "src/basic/hid/rdcuhdco.c", "src/basic/hid/rdcuhdrp.c", "src/basic/hid/rdcuhdtp.c",
    "src/basic/storage/rdcumscw.c",
    "src/basic/storage/rdcumssl.c", "src/basic/storage/rdcumssv.c",
    "src/basic/uas/rdcuasiu.c", "src/basic/uas/rdcuasdc.c", "src/basic/uas/rdcuasmu.c", "src/basic/uas/rdcuasrp.c",
    "src/basic/cdrom/rdcucdco.c", "src/basic/cdrom/rdcucdmc.c", "src/basic/cdrom/rdcuomc.c",
)
TARGETS = (("RDCUW30.386", "0x0300"), ("RDCUENH.386", "0x030A"))
# The largest image, in KB in Windows, that a target may have, where it is less than what
# DOS counts for it (rdcuho.h). What the Windows 3.0 image leaves in Windows' areas, and
# the size of what is loaded for it, are held by scripts/mkstub.py (record 0010, section
# 22.7).
MOST_KB = {}
# The most the loader's tables of each may take, as build.ps1 gives it to selfreloc.py.
LOADER_LIMIT = {"RDCUW30.386": 39740, "RDCUENH.386": 47932}
# The units of each normal link, by object stem (record 0010, section 20.9). A test-only
# unit in a normal link, or a normal unit missing, fails the build.
SHARED_UNITS = ("rdcuent", "{stem}-vmm", "rdcvswt", "rdcuar32", "{stem}-rdcuvxd", "{stem}-rdcuvexe",
                "{stem}-rdcvheap", "{stem}-rdcvpci", "{stem}-rdcuvmou", "{stem}-rdcuvkbd", "{stem}-rdcvexec",
                "rdcubss")
# The sources of the live host, beside the pinned controller and class units.
# The optional parts (record 0010, section 23): --part links a part's units in.
PART_UNITS = {"serial": ("src/vxd/rdcuvser.c", "src/common/rdcusrg.c"),
              "sound": ("src/win386/rdcuvsnd.c", "src/win386/rdcuvsnc.c", "src/common/rdcuapi.c",
                        "src/win386/rdcuvaen.c", "src/win386/rdcuvasy.c"),
              "camera": ("src/vxd/rdcuvcam.c", "src/common/rdcucamg.c", "src/common/rdcucamp.c",
                         "src/common/rdcucamh.c")}
# The units a part takes from rdc-usb-function-drivers, every C unit of these
# folders but the WDM glue, and what the part's own units are compiled with.
PART_CLASS_FOLDERS = {"sound": ("src/class/audio", "src/class/midi")}
PART_WDM = ("rdcuauwg.c", "rdcumdwg.c")
# the class units that are compiled through a unit of ours, which moves their buffers out of the
# image's zero data (src/win386/rdcuvaen.c)
PART_WRAPPED = ("rdcuauen.c", "rdcuausy.c")
# The serial part's units of that tree, which go where the part's own go, and their
# include folder.
PART_PLACED_UNITS = {"serial": (
    "src/class/serial/rdcusrac.c", "src/class/serial/rdcusrch.c", "src/class/serial/rdcusrpt.c",
    "src/class/serial/rdcusrcl.c", "src/manufacturer/serial/ftdi/rdcusrft.c",
    "src/manufacturer/serial/ftdi/rdcusrfb.c", "src/manufacturer/serial/pl2303/rdcusrpl.c",
    "src/manufacturer/serial/cp210x/rdcusrcp.c", "src/manufacturer/serial/ch34x/rdcusrcx.c")}
PART_PLACED_FOLDERS = {"serial": ("src/class/serial",)}
PART_FLAGS = {"serial": ("-dRDCU_API_V09=1", "-dRDCU_ON_CONTRACT"),
              "sound": ("-dRDCU_DOS_AUDIO", "-dRDCU_API_SOUND_ONLY", "-dRDCU_API_V09=1", "-wcd=202")}
# A part's single units of that tree, their folders, and what every unit is compiled
# with when the part is linked.
PART_CLASS_UNITS = {"camera": ("src/class/video/rdcuvdco.c",)}
PART_CLASS_PATHS = {"camera": ("src/class/video",)}
PART_BUILD_FLAGS = {"camera": ("-dRDCU_CAM_GLUE", "-dRDCU_CL_BIGMEM")}


def part_sources(parts, classes):
    """The sources the chosen parts add, each with its part."""
    out = []
    for part in parts:
        out += [(ROOT / name, part) for name in PART_UNITS[part]]
        out += [(classes / name, part) for name in PART_PLACED_UNITS.get(part, ())]
        for folder in PART_CLASS_FOLDERS.get(part, ()):
            units = sorted(path for path in (classes / folder).glob("*.c") if path.name not in (*PART_WDM, *PART_WRAPPED))
            if not units:
                raise SystemExit(f"{classes / folder}: no units")
            out += [(path, part) for path in units]
    return out

LIVE_SOURCES = tuple(
    ROOT / folder / name for folder, names in (
        ("src/vxd", ("rdcuvxfr.c", "rdcuvsvc.c", "rdcuvsyn.c", "rdcuvcls.c", "rdcuvstp.c", "rdcuvirq.c",
                     "rdcuvrun.c", "rdcuvpol.c", "rdcuvdsk.c", "rdcuvfwd.c", "rdcuvpart.c",
                     "rdcuvapi.c", "rdcuvsft.c", "rdcuvapd.c",
                     "rdcuvpsw.c", "rdcuvmsc.c", "rdcuvnvm.c")),
        ("src/nvme", ("rdcunvc.c", "rdcunvs.c", "rdcunvb.c")),
        ("src/adapt", ("rdcuclad.c", "rdcuclch.c", "rdcuclcb.c", "rdcuhdsg.c", "rdcumsux.c", "rdcumssg.c",
                       "rdcuuasx.c")),
        ("src/common", ("rdcublk.c", "rdcucdl.c", "rdcucdx.c")), ("src/dos", ("rdcustor.c",)), ("src/common", ("rdcukey.c", "rdcuspd.c")),
        ("src/win386", ("rdcuvinp.c", "rdcuvinb.c")),
    ) for name in names)
# The bridge of design record 0054, built with --bt alone.
BT_SOURCES = (ROOT / "src/vxd/rdcuvbt.c", ROOT / "src/vxd/rdcuvbtg.c")
# Windows 3.0's VTD has no VTD_Get_Real_Time: its image takes its own unit in place of the
# pinned rdcvvtd.asm, whose object names that service (record 0010, section 22.7).
CLOCK_UNIT = {"0x0300": "{stem}-rdcuvtim", "0x030A": "rdcvvtd"}
NORMAL_UNITS = {
    target: {*SHARED_UNITS, CLOCK_UNIT[target], "{stem}-rdcvclk", "{stem}-rdcvcom", "{stem}-rdcvvmm",
             *("{stem}-" + source.stem for source in LIVE_SOURCES),
             *(Path(name).stem for name in CLASS_UNITS)}
    for _, target in TARGETS
}
# The controller's test hooks: compiled empty, so the map of a normal link names none.
EMPTY_UNITS = {"xhci_cntrace", "xhci_dbg", "xhci_inj", "xhci_suspedge", "xhci_testctl"}
# Units in which nothing is called in these images, so that the linker (option eliminate)
# keeps no symbol of them and its map names none. Each is still compiled and linked.
UNCALLED_UNITS = {"rdcuclock", "rdcuhcwin", "{stem}-rdcuauim", "{stem}-rdcuauvq", "xhci_pirq",
                  "xhci_psw", "xhci_retryentry", "xhci_snap", "xhci_xport"}
# Symbols only the trace and poison builds define.
DIAGNOSTIC_SYMBOLS = ("_rdcu_vxd_trace", "_rdcu_vxd_control_c", "_rdcu_poison_count",
                      "_rdcu_poison_probe", "_rdcu_poison_fill", "_rdcu_poison_skip")

# Services the input host and the disks call (record 0010, sections 21 and 22.10), outside
# the pinned helpers' services.txt. Each number is checked against the VMM.INC, VKD.INC and
# VMD.INC tables of the 3.0 and the 3.1 kit.
INPUT_SERVICES = {
    ("VMM", "Get_Cur_VM_Handle"): 0x01,
    ("VMM", "Get_Next_VM_Handle"): 0x3B,
    ("VMM", "Get_Profile_String"): 0xB3,
    ("VMM", "Get_Exec_Path"): 0xB6,
    ("VMM", "Validate_VM_Handle"): 0x05,
    ("VMM", "_GetFreePageCount"): 0x5A,
    ("VMM", "_LinPageLock"): 0x63,
    ("VMM", "_LinPageUnLock"): 0x64,
    ("VMM", "Allocate_V86_Call_Back"): 0x0B,
    ("VMM", "Call_Priority_VM_Event"): 0x14,
    ("VMM", "Cancel_Priority_VM_Event"): 0x15,
    ("VMM", "Begin_Critical_Section"): 0x1F,
    ("VMM", "End_Critical_Section"): 0x20,
    ("VMM", "Hook_V86_Int_Chain"): 0x41,
    ("VMM", "Simulate_Far_Call"): 0x48,
    ("VMM", "Simulate_Far_Ret"): 0x4A,
    ("VMM", "Begin_Nest_V86_Exec"): 0x82,
    ("VMM", "Begin_Nest_Exec"): 0x83,
    ("VMM", "Exec_Int"): 0x84,
    ("VMM", "Resume_Exec"): 0x85,
    ("VMM", "End_Nest_Exec"): 0x86,
    ("VMM", "Set_V86_Exec_Mode"): 0x89,
    ("VMM", "Set_PM_Exec_Mode"): 0x8A,
    ("VMM", "Save_Client_State"): 0x8D,
    ("VMM", "Restore_Client_State"): 0x8E,
    ("DOSMGR", "DOSMGR_Get_IndosPtr"): 0x04,
    ("DOSMGR", "DOSMGR_Get_DOS_Crit_Status"): 0x08,
    ("VKD", "VKD_Force_Keys"): 0x07,
    ("VKD", "VKD_Get_Kbd_Owner"): 0x08,
    ("VMD", "VMD_Get_Mouse_Owner"): 0x02,
}
# The --test-hold images alone.
HOLD_SERVICES = {
    target: owner + ", the owner in the probe's lines\n"
    for target, owner in (("0x0300", "VXD!0001.0029 all VMM Get_Crit_Section_Status"),
                          ("0x030A", "VXD!0001.00F1 all VMM Get_Crit_Status_No_Block"))}
# A false match of the import scan in the 3.0 --test-hold image: the bytes of a relative
# call to RdcuSvcMemAlloc_ in HcdThreadCommandRaw_.
HOLD_SERVICES["0x0300"] += "VXD!C189.7FFB all SCAN xhci_xferio E8CD20FBFF89C1 HcdThreadCommandRaw_ calls RdcuSvcMemAlloc_ via CALL rel32.\n"
# Those of the interrupt lines, which the Windows 3.1x image alone calls (record 0010,
# section 22.11), checked against the 3.1 kit's VPICD.INC table.
LINE_SERVICES = {
    ("VPICD", "VPICD_Virtualize_IRQ"): 0x01,
    ("VPICD", "VPICD_Phys_EOI"): 0x04,
    ("VPICD", "VPICD_Physically_Mask"): 0x08,
    ("VPICD", "VPICD_Physically_Unmask"): 0x09,
}


def live_services(release):
    return INPUT_SERVICES if release == "3.0" else {**INPUT_SERVICES, **LINE_SERVICES}


INPUT_DEVICE_IDS = {"DOSMGR": 0x15, "VKD": 0x0D, "VMD": 0x0C}
# The kit files read for the input services, by their SHA-256. The kits share VKD.INC.
INPUT_KIT_FILES = {
    "DOSMGR.INC": ("09e38e04e6b0ba1b08e6af608e97ce0266d83a0bc2922411215ecaf50cb9f350",
                   "17251f4c65234e1f976c1b75df894c6ba32ac942c241dbcfc91baf6aa7d3b79e",
                   "716a6ee2c595ac33087ac8b5adcff6d14a938f98d19dcbc28a3f1f1f201d17e1"),
    "VKD.INC": ("11becff50b3fed4f080a795925788f670c2bde6f645926c8bf6198b61211b947",),
    "VMD.INC": ("082d82ee763703d6114046064c717e4d8ac1206f895f47cca7d7f33995e74457",
                "dc2ff619f5ea897a140d008d47895cf97093763ba32e6132a05bd124b7aee45b"),
}


def read_input_kit(api, folder):
    """The DOSMGR, VKD and VMD service tables of a kit, each file by its pinned hash."""
    tables = {}
    for name, digests in INPUT_KIT_FILES.items():
        matches = [entry for entry in folder.iterdir() if entry.name.upper() == name]
        if len(matches) != 1:
            raise ValueError(f"{folder}: expected one {name}")
        raw = matches[0].read_bytes()
        if hashlib.sha256(raw).hexdigest() not in digests:
            raise ValueError(f"{matches[0]}: not the recorded file")
        device = name.split(".", 1)[0]
        tables[device] = {entry: number for number, entry in
                          api["table"](raw.decode("latin-1"), device)}
    return tables


# Set by --images-only: a diagnostic kit for a guest, with the host suites left out.
IMAGES_ONLY = False


def run(command, work, env, timeout=120, output=None):
    if IMAGES_ONLY and any("tests" in Path(str(arg)).parts or "--self-test" == str(arg) for arg in command):
        return
    command = [str(arg) for arg in command]
    suite = "--jobs" in command
    if suite and altpar.PLACES in os.environ:
        # its copies wait for the build's places, one for each, beside those of other suites
        timeout *= 4
    with contextlib.nullcontext() if suite else altpar.shared_place():
        subprocess.run(command, cwd=work, env=env if suite else altpar.placed_env(env), check=True,
                       timeout=timeout, stdout=output, stderr=output and subprocess.STDOUT)


class Beside:
    """The host suites, which read nothing of each other's: in a build that shares its places
    (tests/altpar.py) they run beside each other; else each in its turn. finish() writes what each
    printed in the order given, and raises the first failure once all have ended. Where main()
    fails before it, finish() is called all the same, so that no suite's failure is lost."""

    last = None

    def __init__(self):
        Beside.last = self
        self.pool = ThreadPoolExecutor(8) if altpar.PLACES in os.environ else None
        self.suites = []

    def run(self, command, work, env, timeout=120):
        if not self.pool:
            return run(command, work, env, timeout)
        output = tempfile.TemporaryFile()
        self.suites.append((output, self.pool.submit(run, command, work, env, timeout, output)))

    def finish(self):
        failure = None
        suites, self.suites = self.suites, []
        for output, suite in suites:
            error = suite.exception()
            output.seek(0)
            sys.stdout.flush()
            sys.stdout.buffer.write(output.read())
            sys.stdout.buffer.flush()
            output.close()
            if error:
                print("a host suite failed: %s" % error, flush=True)
            failure = failure or error
        if failure:
            raise failure


def check_header(image, device_id=0x6D40, device_name=b"RDCUENH "):
    """Check the Windows LE header and the DDB at its ordinal-one entry."""
    data = image.read_bytes()
    try:
        used, blocks = struct.unpack_from("<HH", data, 2)
        le, = struct.unpack_from("<I", data, 0x3C)
        if (data[:2] != b"MZ" or (blocks - 1) * 512 + (used or 512) != len(data)
                or data[le:le + 12] != b"LE\0\0\0\0\0\0\x02\0\x04\0"):
            raise ValueError("expected a full-length MZ stub and a Windows 386 LE header")

        def header(offset):
            return struct.unpack_from("<I", data, le + offset)[0]

        entry = le + header(0x5C)
        count, kind, obj, flags, offset = struct.unpack_from("<BBHBI", data, entry)
        if count != 1 or kind != 3 or flags & 3 != 3 or not 1 <= obj <= header(0x44):
            raise ValueError("expected an exported, shared 32-bit DDB entry at ordinal one")
        objtab = le + header(0x40) + (obj - 1) * 24
        size, _, objflags, first, pages = struct.unpack_from("<5I", data, objtab)
        if not objflags & 0x02:
            raise ValueError("DDB object must be writable")
        page_size = header(0x28)
        if not page_size:
            raise ValueError("LE header has a zero page size")
        page, within = divmod(offset, page_size)
        if offset + 80 > size or within + 80 > page_size or first == 0 or page >= pages:
            raise ValueError("DDB entry outside its object's file data")
        page_map = le + header(0x48) + (first - 1 + page) * 4
        file_page = int.from_bytes(data[page_map:page_map + 3], "big")
        data_start = header(0x80)
        if (not 1 <= file_page <= header(0x14) or data[page_map + 3] != 0
                or data_start % 512 or not header(0x84) or not objflags & 0x40):
            raise ValueError("expected a file-backed DDB in a preloaded object")
        ddb = data_start + (file_page - 1) * page_size + within
        sdk, device, name, order = struct.unpack_from("<HH4x8sI", data, ddb + 4)
        if (sdk, device, name, order) != (0x030A, device_id, device_name, 0x80000000):
            raise ValueError("unexpected SDK stamp, device id, name or init order")
    except (IndexError, struct.error, ValueError) as error:
        raise SystemExit(f"{image.name}: {error}") from error
    print(f"{image.name}: Windows LE header and DDB checked", flush=True)


def inventory(tree, patterns):
    units = []
    for pattern in patterns:
        matches = sorted(tree.glob(pattern))
        if not matches:
            raise ValueError(f"{tree}: no units match {pattern}")
        units.extend(matches)
    return units


def host_layout(core):
    header = (core / "src/include/rdcuhost.h").read_text(encoding="ascii")
    major, minor = (int(re.search(rf"^#define\s+RDCU_CONTRACT_{part}\s+(\d+)UL",
                                  header, re.M)[1]) for part in ("MAJOR", "MINOR"))
    count = int(re.search(r"^#define\s+RDCU_SET_COUNT\s+(\d+)UL\b", header, re.M)[1])
    return (major << 16) | minor, count


def compile_inventory(compiler, obj, env, core, classes, target, core_units, class_units):
    destination = obj / ("vxd" + target[2:])
    destination.mkdir(exist_ok=True)
    core_includes = [core / folder for folder in ("src/include", "src/common", "src/xhci")]
    class_includes = [classes / folder for folder in CLASS_PATHS]
    linked_objects = []
    for units, includes, flags in (
        (core_units, core_includes, ["-dRDCU_ON_CONTRACT", "-wcd=202"]),
        (class_units, class_includes, ["-dRDCUMS_TAKE_LOST"]),
    ):
        objects = []
        for source in units:
            unit = destination / (source.stem + ".obj")
            run([compiler, "-q", "-bt=windows", "-mf", "-s", "-zl", "-zm", *optimised(target), "-wx", "-we",
                 "-nt=_LTEXT", "-nc=CODE", "-dRDCV_WIN3", "-dRDCU_VMM_TARGET=" + target,
                 *flags, *("-i=" + str(folder) for folder in includes),
                 "-fo=" + str(unit), source], obj, env)
            objects.append(unit)
        linked_objects.extend(objects)
    print(f"{target}: compiled {len(core_units)} controller and {len(class_units)} class units",
          flush=True)
    return linked_objects


def le_word(data, offset):
    return struct.unpack_from("<I", data, offset)[0]


def internal_fixups(data, at, end, name):
    """A page's fixup records by source: 32-bit offsets (7) and self-relative ones (8) in this image."""
    found = []
    while at < end:
        kind, flags, source, obj = struct.unpack_from("<BBhB", data, at)
        if kind not in (7, 8) or flags & ~0x10:
            raise SystemExit(f"{name}: a fixup record of an unknown kind")
        target = struct.unpack_from("<I" if flags else "<H", data, at + 5)[0]
        found.append((source, kind, obj, target))
        at += 9 if flags else 7
    if at != end:
        raise SystemExit(f"{name}: the page's fixup records do not end with it")
    return sorted(found)


def linked_page(data, number, offset):
    le = le_word(data, 0x3C)
    obj = le + le_word(data, le + 0x40) + 24 * (number - 1)
    size = le_word(data, le + 0x28)
    page, within = divmod(offset, size)
    first = le_word(data, obj + 12) - 1
    if first < 0 or page >= le_word(data, obj + 16):
        raise SystemExit("Expected file-backed LE symbol")
    entry = le + le_word(data, le + 0x48) + 4 * (first + page)
    file_page = int.from_bytes(data[entry:entry + 3], "big")
    if not file_page or data[entry + 3]:
        raise SystemExit("Expected valid LE file page")
    return le_word(data, le + 0x80) + (file_page - 1) * size + within, first + page


def symbol_address(map_text, name):
    symbol = re.search(r"^([0-9a-f]+):([0-9a-f]+)[*+]? +" + name + r"$",
                       map_text, re.M | re.I)
    if not symbol:
        raise SystemExit(f"Missing linked symbol {name}")
    return tuple(int(value, 16) for value in symbol.groups())


def linked_symbol(data, map_text, name, delta=0):
    obj, offset = symbol_address(map_text, name)
    return linked_page(data, obj, offset + delta)[0]


def check_bss(map_text, link_map):
    bounds = re.search(r"^_BSS +BSS +DGROUP +([0-9a-f]+):([0-9a-f]+) +([0-9a-f]+)",
                       map_text, re.M | re.I)
    if bounds:
        obj, start, size = (int(value, 16) for value in bounds.groups())
        first = f"{obj:04x}:{start:08x}"
        end = f"{obj:04x}:{start + size - 4:08x}"
        if (re.search(r"^" + first + r"[*+]? +RDCU_BSS_FIRST$", map_text, re.M | re.I)
                and re.search(r"^" + end + r"[*+]? +RDCU_BSS_END$", map_text, re.M | re.I)):
            return obj, start, size
    raise SystemExit(f"{link_map}: BSS clear does not bracket the complete BSS")


def optimised(target):
    """The image for Windows 3.0 is compiled for size (record 0010, section 22.7)."""
    return ("-ox", "-os") if target == "0x0300" else ("-ox",)


def check_memory(image, most=None, parts=()):
    """The image's memory in Windows, in whole pages, within what DOS counts for it (rdcuho.h).
    The pages that the sound part takes at its start count for DOS, not against the loader."""
    data = image.read_bytes()
    le, = struct.unpack_from("<I", data, 0x3C)
    page, = struct.unpack_from("<I", data, le + 0x28)
    table, count = struct.unpack_from("<II", data, le + 0x40)
    kb = sum(-(-struct.unpack_from("<I", data, le + table + 24 * i)[0] // page) * page for i in range(count)) // 1024
    header = (ROOT / "src/include/rdcuho.h").read_text(encoding="ascii")
    room = int(re.search(r"^#define RDHO_NEED_VXD_KB (\d+)UL", header, re.M)[1])
    sound = (ROOT / "src/win386/rdcuvsnc.h").read_text(encoding="ascii")
    paged = int(re.search(r"^#define RDCU_VSND_PAGED_KB (\d+)UL", sound, re.M)[1]) if "sound" in parts else 0
    # the count is for the images with their parts; a build without them, or a diagnostic
    # kit's without the parts' compile, is smaller. The 256 KB leaves the count as it was while
    # the parts being added for release 0.1.1.0 take up what leaving out uncalled code freed; once
    # they are merged, the count is set from the images and the margin narrowed again
    if not (room - 256 if parts and not IMAGES_ONLY else 0) <= kb + paged <= room:
        raise SystemExit(f"{image.name}: {kb} KB in Windows and {paged} KB of pages, "
                         f"RDHO_NEED_VXD_KB in rdcuho.h counts {room} KB")
    most = MOST_KB.get(image.name, room) if most is None else most
    if kb > most:
        raise SystemExit(f"{image.name}: {kb} KB in Windows, more than the {most} KB its loader is given")
    print(f"{image.name}: {kb} KB in Windows, {room} KB counted, {most} KB allowed")
    return kb


def check_file_backed(image, map_text):
    """Issue 13 of WINUSB (task 7.9): Windows 3.1's loader reads each object's pages from
    the file and leaves the rest of them as the previous session left them. Every linked
    byte of the data object must be read from the file or lie in the cleared BSS, and every
    other object must be read from the file whole. The alignment gap before the BSS holds
    no datum and may be left out of the file."""
    obj, first, size = check_bss(map_text, image)
    initialized = initialized_end(map_text, obj)
    objects = PACKAGE["le_objects"](image.read_bytes())
    backed = PACKAGE["file_backed"](objects[obj - 1])
    if backed < initialized:
        raise SystemExit(f"{image.name}: initialized data past the file's pages "
                         f"({backed:#x} of {initialized:#x} bytes read from the file)")
    for name, symbol in re.findall(r"^([0-9a-f]+:[0-9a-f]+)[*+]? +(\S+)$", map_text, re.M | re.I):
        number, offset = (int(value, 16) for value in name.split(":"))
        if number == obj and not (offset < initialized or first <= offset < first + size):
            raise SystemExit(f"{image.name}: {symbol} is neither read from the file nor cleared")
    for number, item in enumerate(objects, 1):
        if number != obj and PACKAGE["file_backed"](item) < item["size"]:
            raise SystemExit(f"{image.name}: object {number} is not read from the file whole")
    print(f"{image.name}: {initialized:#x} bytes of initialized data read from the file, "
          f"{size:#x} bytes of BSS cleared", flush=True)


def initialized_end(map_text, obj):
    """The end of the data object's last segment that is not BSS, from the map's segment table."""
    ends = [int(offset, 16) + int(length, 16) for kind, number, offset, length in re.findall(
        r"^\w+ +(\w+) +DGROUP +([0-9a-f]+):([0-9a-f]+) +([0-9a-f]+)\r?$", map_text, re.M | re.I)
        if int(number, 16) == obj and kind.upper() != "BSS"]
    if not ends:
        raise SystemExit("no initialized segment in the data object")
    return max(ends)


def map_units(map_text):
    return {Path(name.strip()).stem.lower()
            for name in re.findall(r"^Module: ([^(\r\n]+)\(", map_text, re.M)}


def check_normal_link(image, map_text, target, linked):
    """No diagnostic hook in a normal link: its units exactly, no diagnostic symbol and no
    diagnostic marker emission in its code (record 0010, section 20.9). The units are held
    in the link's inputs, LINKED, each once and the empty hooks among them, and in its map,
    which names no empty unit and none of which nothing is kept (UNCALLED_UNITS)."""
    stem = image.stem.lower()
    expected = {unit.format(stem=stem) for unit in NORMAL_UNITS[target]}
    inputs = Counter(Path(unit).stem.lower() for unit in linked)
    wanted = Counter(expected | EMPTY_UNITS)
    if inputs != wanted:
        raise SystemExit(f"{image.name}: normal link inputs differ: "
                         f"{sorted(((inputs - wanted) + (wanted - inputs)).elements())}")
    actual = map_units(map_text)
    expected -= {unit.format(stem=stem) for unit in UNCALLED_UNITS} - actual
    if actual != expected:
        raise SystemExit(f"{image.name}: normal link units differ: {sorted(actual ^ expected)}")
    found = [name for name in DIAGNOSTIC_SYMBOLS
             if re.search(r"^[0-9a-f]+:[0-9a-f]+[*+]? +" + name + r"$", map_text, re.M | re.I)]
    if found:
        raise SystemExit(f"{image.name}: diagnostic symbols in a normal link: {found}")
    hooks = PACKAGE["diagnostic_writes"](image.read_bytes())
    if hooks:
        raise SystemExit(f"{image.name}: diagnostic marker in a normal link: {hooks}")
    print(f"{image.name}: normal link of {len(actual)} units, no diagnostic hook", flush=True)


def check_alterations(image, map_text, target, linked, work):
    """Altered copies of a normal image the two checks above must reject."""
    work.mkdir(parents=True, exist_ok=True)
    data = image.read_bytes()
    obj, first, _ = check_bss(map_text, image)
    initialized = initialized_end(map_text, obj)
    le = le_word(data, 0x3C)
    objects = PACKAGE["le_objects"](data)
    # The linker stops writing the data object before the end of its initialized data.
    short = bytearray(data)
    # (its page count: the file's last-page length is another object's where that one follows)
    row = le + le_word(data, le + 0x40) + 24 * (obj - 1)
    struct.pack_into("<I", short, row + 16, (initialized - 5) // le_word(data, le + 0x28))
    if PACKAGE["file_backed"](PACKAGE["le_objects"](short)[obj - 1]) >= initialized:
        raise SystemExit(f"{image.name}: the data object does not end the file's pages")
    # A diagnostic marker emission planted in the code object, past the entry.
    hooked = bytearray(data)
    code = objects[0]["spans"][0][0] + 64
    hooked[code:code + 4] = bytes.fromhex("B0 52 E6 E9")
    hooked[code + 4:code + 8] = bytes.fromhex("B0 44 E6 E9")
    cases = (
        ("short-data", short, map_text, check_file_backed, "initialized data past the file's pages"),
        ("late-symbol", data, map_text.replace(
            f"{obj:04x}:{first:08x}* RDCU_BSS_FIRST",
            f"{obj:04x}:{first:08x}* RDCU_BSS_FIRST\n{obj:04x}:{objects[obj - 1]['size']:08x}  _rdcu_late", 1),
         check_file_backed, "_rdcu_late is neither read from the file nor cleared"),
        ("test-unit", data, map_text.replace("Module: ", "Module: rdcupsn.obj(x)\nModule: ", 1),
         check_normal_link, "normal link units differ"),
        ("trace-symbol", data, map_text + f"\n0001:00000010  _rdcu_vxd_trace\n",
         check_normal_link, "diagnostic symbols in a normal link"),
        ("marker", hooked, map_text, check_normal_link, "diagnostic marker in a normal link"),
    )
    for name, content, text, check, reason in cases:
        if text is map_text and content is data:
            raise SystemExit(f"{name}: the alteration changed nothing")
        copy = work / name / image.name
        copy.parent.mkdir(exist_ok=True)
        copy.write_bytes(content)
        try:
            check(copy, text) if check is check_file_backed else check(copy, text, target, linked)
        except SystemExit as error:
            if reason not in str(error):
                raise
            print(f"{image.name}: altered copy {name} rejected: {reason}", flush=True)
        else:
            raise SystemExit(f"{image.name}: altered copy {name} was accepted")
        copy.unlink()
    # Link inputs that the map cannot tell apart: an uncalled unit or an empty hook left out,
    # and a unit given twice.
    for name, inputs in (
            ("uncalled-left-out", [unit for unit in linked if Path(unit).stem != "rdcuclock"]),
            ("empty-left-out", [unit for unit in linked if Path(unit).stem != "xhci_dbg"]),
            ("given-twice", [*linked, linked[-1]])):
        try:
            check_normal_link(image, map_text, target, inputs)
        except SystemExit as error:
            if "normal link inputs differ" not in str(error):
                raise
            print(f"{image.name}: altered link {name} rejected: normal link inputs differ", flush=True)
        else:
            raise SystemExit(f"{image.name}: altered link {name} was accepted")


def check_one_hook(image, data):
    """The linked image takes one V86 interrupt and it is INT 24h, whatever the source wrote:
    one call of service 00010041h (INT 20h, dd 00010041h), behind MOV EAX,24h and MOV ESI."""
    calls = [m.start() for m in re.finditer(re.escape(bytes.fromhex("cd 20 41 00 01 00")), data)]
    if (len(calls) != 1 or bytes.fromhex("cd 20 41 80 01 00") in data
            or data[calls[0] - 10:calls[0] - 4] != bytes.fromhex("b8 24 00 00 00 be")):
        raise SystemExit(f"{image.name}: not exactly one V86 interrupt hook, INT 24h's")


def check_dispatch(image, map_text):
    """Verify the normal LE entry, its BSS clear and its dispatch target."""
    symbol = re.search(r"^([0-9a-f]+):([0-9a-f]+)[*+]? +_rdcu_vxd_control$",
                       map_text, re.M | re.I)
    code = re.search(r"^_LTEXT +CODE +AUTO +([0-9a-f]+):00000000 ", map_text, re.M | re.I)
    if not symbol or not code or symbol[1] != code[1]:
        raise SystemExit(f"{image.name}: the control dispatch must share the entry code object")
    data = image.read_bytes()
    code_obj = int(code[1], 16)
    start, page = linked_page(data, code_obj, 0)
    control = linked_symbol(data, map_text, "RDCU_DDB", delta=24)
    if le_word(data, control) != 0:
        raise SystemExit(f"{image.name}: DDB must enter at the start of the code object")
    obj, first, size = check_bss(map_text, image)
    end = first + size - 4
    # Verify every instruction from entry to dispatch. EAX is zero on the
    # clear path, and the other path skips straight to the argument pushes.
    code_bytes = data[start:start + 36]
    if (code_bytes[:7] != bytes.fromhex("60 fc 85 c0 75 16 b9")
            or code_bytes[11] != 0xBF
            or code_bytes[19:32] != bytes.fromhex("89 01 83 c1 04 39 f9 72 f7 53 52 50 e8")
    ):
        raise SystemExit(f"{image.name}: unexpected instructions before dispatch")
    bound_ops = {b"\x83\xc7": 1, b"\x83\xef": -1}
    operation = bound_ops.get(code_bytes[16:18])
    if operation is None:
        raise SystemExit(f"{image.name}: unexpected BSS bound instruction")
    ecx, edi = struct.unpack("<II", code_bytes[7:11] + code_bytes[12:16])
    if (ecx, edi) != (first, end):
        raise SystemExit(f"{image.name}: linked BSS address operands differ")
    if 36 + struct.unpack_from("<i", code_bytes, 32)[0] != int(symbol[2], 16):
        raise SystemExit(f"{image.name}: near dispatch call does not resolve to _rdcu_vxd_control")

    # The LE loader adds the same data-object base to both absolute
    # operands. These are the two internal 32-bit offset fixups in the
    # entry, with no relocation on the branch or near call. WLINK may
    # write another record of the page before them.
    le = le_word(data, 0x3C)
    pages = le + le_word(data, le + 0x68)
    records = le + le_word(data, le + 0x6C)
    entry = [fix for fix in internal_fixups(data, records + le_word(data, pages + page * 4),
                                            records + le_word(data, pages + page * 4 + 4), image.name)
             if fix[0] < 36]
    if entry != [(7, 7, obj, first), (12, 7, obj, end)]:
        raise SystemExit(f"{image.name}: linked BSS address fixups differ")
    ddb, ddb_page = linked_page(data, obj, 0)
    ddb_fix = records + le_word(data, pages + ddb_page * 4)
    # WLINK places the DDB at the start of DGROUP and its control slot's
    # relocation first in that page's fixups.
    if (control != ddb + 24
            or data[ddb_fix:ddb_fix + 7] != struct.pack("<BBHBH", 7, 0, 24, code_obj, 0)):
        raise SystemExit(f"{image.name}: DDB control relocation differs")

    # Execute the verified clear against poisoned data.
    guard = b"\xa5" * 4
    memory = bytearray(guard * (size // 4 + 2))
    edi += operation * struct.unpack_from("<b", code_bytes, 18)[0]
    while True:
        offset = ecx - first + len(guard)
        if not 0 <= offset <= len(memory) - 4:
            raise SystemExit(f"{image.name}: linked BSS clear writes outside guarded memory")
        struct.pack_into("<I", memory, offset, 0)
        ecx += 4
        if ecx >= edi:
            break
    if memory != guard + bytes(size) + guard:
        raise SystemExit(f"{image.name}: linked BSS clear has wrong bounds")
    print(f"{image.name}: linked entry clears the full BSS and resolves near dispatch", flush=True)


def check_mouse_pm(data, map_text):
    ddb_obj, ddb_offset = symbol_address(map_text, "RDCU_DDB")
    thunk_obj, thunk_offset = symbol_address(map_text, "Mouse_PM_API")
    api_obj, api_offset = symbol_address(map_text, "_rdcu_mouse_pm_api")
    code_obj, _ = symbol_address(map_text, "_rdcu_vxd_control")
    slot, page = linked_page(data, ddb_obj, ddb_offset + 32)
    le = le_word(data, 0x3C)
    pages = le + le_word(data, le + 0x68)
    records = le + le_word(data, le + 0x6C)
    first = records + le_word(data, pages + page * 4)
    end = records + le_word(data, pages + (page + 1) * 4)
    # The PM slot follows the control slot in the DDB's page fixups.
    fix = first + 7
    source = (ddb_offset + 32) % le_word(data, le + 0x28)
    if (thunk_obj != code_obj or le_word(data, slot) != thunk_offset
            or fix + 7 > end
            or data[fix:fix + 7] != struct.pack("<BBHBH", 7, 0, source,
                                                thunk_obj, thunk_offset)):
        raise SystemExit("DDB PM slot relocation differs")

    # Walk the thunk through the VMM call, VM check and argument pushes
    # to the near C call. Resolve its signed displacement in the code object.
    prefix = bytes.fromhex("9c 60 fc cd 20 03 00 01 00 31 c0 3b 5c 24 10 "
                           "0f 94 c0 ff 74 24 08 50 e8")
    call_offset = thunk_offset + len(prefix)
    call, _ = linked_page(data, thunk_obj, call_offset)
    actual_prefix = bytes(data[linked_page(data, thunk_obj, offset)[0]]
                          for offset in range(thunk_offset, call_offset))
    if actual_prefix != prefix:
        raise SystemExit("DDB PM thunk instructions differ")
    displacement = struct.unpack_from("<i", data, call)[0]
    if api_obj != thunk_obj or call_offset + 4 + displacement != api_offset:
        raise SystemExit("DDB PM thunk call does not resolve to _rdcu_mouse_pm_api")
    return fix + 5, call


def check_mouse_pm_alterations(image, map_text):
    data = image.read_bytes()
    fix, call = check_mouse_pm(data, map_text)
    print(f"{image.name}: DDB PM slot and near call resolve", flush=True)
    for offset, reason in (
            (fix, "DDB PM slot relocation differs"),
            (call, "DDB PM thunk call does not resolve to _rdcu_mouse_pm_api")):
        altered = bytearray(data)
        altered[offset] ^= 1
        try:
            check_mouse_pm(altered, map_text)
        except SystemExit as error:
            if str(error) != reason:
                raise
            print(f"{image.name}: altered image rejected (exit 1): {reason}", flush=True)
        else:
            raise SystemExit(f"{image.name}: altered PM entry accepted")


# Windows 3.0 puts the objects of all VxDs into two areas of 1 MB by their marking:
# executable objects in one, objects marked readable, writable, shared and not executable
# in the other, which has nearly all its room free. Code runs in both (record 0010,
# section 22.7). Windows 3.1's second area is small, so its image keeps the linker's marking.
SECOND_ARENA_FLAGS = 0x2063            # read, write, preload, shared, 32-bit
SECOND_ARENA_IMAGES = ("RDCUW30.386",)


def object_flags(data):
    """The file offset of each LE object's flags."""
    le = struct.unpack_from("<I", data, 0x3C)[0]
    table = le + struct.unpack_from("<I", data, le + 0x40)[0]
    return [table + 24 * i + 8 for i in range(struct.unpack_from("<I", data, le + 0x44)[0])]


# The code of the sound and camera parts has an object of its own in the Windows 3.0 image,
# which keeps the linker's marking: the second area has no room for every part at once
# (design record 0056). The second area's share is USBWIN 1.3's figure for the data objects of
# all VxDs together (src/buildtools/fixvxd.py, DATA_ARENA_30_MM, D2000h): of the area's 1 MB,
# Windows 3.0 needs a free run of up to 2D000h for its page tables on a PC with 16 MB or more.
# The first area's share is 768 KB less the 504 KB of WINAUDIO.386, both of whose objects are
# executable, less a margin.
HIGH_SEGMENT = "_XTEXT"
HIGH_PARTS = ("sound", "camera", "serial")
def high_object(map_text):
    """The number of the object of HIGH_SEGMENT, 0 where the image has none."""
    found = re.search(r"^" + HIGH_SEGMENT + r" +CODE +AUTO +([0-9a-f]+):00000000 ", map_text, re.M | re.I)
    return int(found[1], 16) if found else 0


def mark_second_arena(image, high=0):
    data = bytearray(image.read_bytes())
    for number, at in enumerate(object_flags(data), 1):
        if number != high:
            struct.pack_into("<I", data, at, SECOND_ARENA_FLAGS)
    image.write_bytes(data)


def check_arena(name, data, high=0):
    """Every object of an image for the second area is marked for it; none of another's is."""
    flags = [struct.unpack_from("<I", data, at)[0] for at in object_flags(data)]
    if name in SECOND_ARENA_IMAGES:
        if any(value != SECOND_ARENA_FLAGS for number, value in enumerate(flags, 1) if number != high) or \
                high and not flags[high - 1] & 4:
            raise SystemExit(f"{name}: an object is not marked for Windows 3.0's second area")
    elif not flags[0] & 4:
        raise SystemExit(f"{name}: its code is not marked executable")


def check_arena_alterations(image, high=0):
    data = image.read_bytes()
    check_arena(image.name, data, high)
    altered = bytearray(data)
    altered[object_flags(data)[0]] ^= 4                 # the code object's executable bit
    try:
        check_arena(image.name, altered, high)
    except SystemExit as error:
        print(f"{image.name}: altered image rejected (exit 1): {error}", flush=True)
    else:
        raise SystemExit(f"{image.name}: an object marked for the wrong area was accepted")


# Writes into the code object that are meant: names from the link map. None today.
CODE_WRITES_MEANT = ()


def writes_memory(before):
    """Whether the bytes before a 32-bit address end an instruction's start that writes there:
    the address alone or added to registers (mod 00 or 10, with or without a SIB byte)."""
    # A2/A3 (the accumulator to an address) are also ModR/M bytes; taken as stores always, so
    # that none is missed: a load refused for it (mov esp,[ebx+label]) is named above.
    if before[-1:] in (b"\xa2", b"\xa3"):
        return True
    for tail, sib in ((before, False), (before[:-1], True)):
        if len(tail) < 2:
            continue
        m = tail[-1]
        alone = not sib and (m & 0xC7 == 0x05 or m & 0xC0 == 0x80 and m & 7 != 4)
        indexed = sib and (m & 0xC7 == 0x04 and before[-1] & 7 == 5 or m & 0xC7 == 0x84)
        if not (alone or indexed):
            continue
        op, ext = tail[-2], tail[-1] >> 3 & 7
        # With registers added (mod 10) only the plain stores and groups: the other opcodes here
        # match the last bytes of an earlier instruction before mov r32,imm32.
        if m & 0xC0 == 0x80 and op not in (0x88, 0x89, 0x86, 0x87, 0xC6, 0xC7, 0x80, 0x81, 0x83,
                                           0xF6, 0xF7, 0xFE, 0xFF):
            continue
        if (op in (0x88, 0x89, 0x86, 0x87, 0x00, 0x01, 0x08, 0x09, 0x10, 0x11, 0x18, 0x19,
                   0x20, 0x21, 0x28, 0x29, 0x30, 0x31, 0x8F, 0xC0, 0xC1, 0xD0, 0xD1, 0xD2, 0xD3)
                or op in (0xC6, 0xC7) and ext == 0
                or op in (0x80, 0x81, 0x83) and ext != 7
                or op in (0xF6, 0xF7) and ext in (2, 3)
                or op in (0xFE, 0xFF) and ext in (0, 1)):
            return True
        if tail[-3:-2] == b"\x0f" and (
                op in (0xA4, 0xA5, 0xAB, 0xAC, 0xAD, 0xB3, 0xBA, 0xBB, 0xB0, 0xB1, 0xC0, 0xC1) or 0x90 <= op <= 0x9F):
            return True
    return False


def check_stores(data, map_text, name, meant=CODE_WRITES_MEANT):
    """No instruction may write to a fixed address in the code object, but for the named
    exceptions: a data symbol framed against the code segment (an assembler's external
    declared under it) makes every such write land in the image's own instructions."""
    le = le_word(data, 0x3C)
    pages, records = le + le_word(data, le + 0x68), le + le_word(data, le + 0x6C)
    codes = [1] + [number for number in (high_object(map_text),) if number]
    size = le_word(data, le + 0x28)
    symbols = {code: sorted((int(offset, 16), symbol) for offset, symbol in
                            re.findall(r"^%04x:([0-9a-f]+)[*+]? +(\S+)\r?$" % code, map_text, re.M | re.I))
               for code in codes}
    bad = []
    for number in codes:
        obj_row = le + le_word(data, le + 0x40) + 24 * (number - 1)
        first, count = le_word(data, obj_row + 12) - 1, le_word(data, obj_row + 16)
        # The object's pages as one piece: an instruction may begin on the page before its address.
        starts = [linked_page(data, number, page * size)[0] for page in range(count)]
        code = b"".join(bytes(data[start:start + size]) for start in starts)
        for page in range(count):
            at = records + le_word(data, pages + (first + page) * 4)
            end = records + le_word(data, pages + (first + page) * 4 + 4)
            for source, kind, obj, target in internal_fixups(data, at, end, name):
                here = page * size + source        # negative: the record of an address that began before
                if kind != 7 or obj not in codes or here < 1:
                    continue
                if not writes_memory(code[max(here - 4, 0):here]):
                    continue
                owner = next((symbol for offset, symbol in reversed(symbols[obj]) if offset <= target), "?")
                # A switch's table, jmp [edx or ebx + table]: the ModR/M byte reads as the store A2 or A3.
                # Only a table before the jump, with at most the label of its routine between them.
                if number == obj and code[max(here - 2, 0):here] in (b"\xff\xa2", b"\xff\xa3") and \
                        target < here and sum(target < offset <= here for offset, _ in symbols[obj]) <= 1:
                    continue
                if owner not in meant:
                    bad.append(f"page {page} offset {source:x} writes {target:x} (in {owner})")
    if bad:
        raise SystemExit(f"{name}: {len(bad)} writes into the code object: " + "; ".join(bad[:12]))


def check_externs(sources, map_text, name):
    """The class itself, from the sources and the map: an external declared while a code
    segment is current is framed against it, so it has to be code, or every use has to
    name its frame (wrt). The sources as written: a macro that renames a symbol is not seen."""
    codes = (1, high_object(map_text))              # _LTEXT, and _XTEXT where there is one
    bad = []
    for source in sources:
        lines = [line.split(";")[0] for line in source.read_text(encoding="ascii").splitlines()]
        in_code = False
        for line in lines:
            words = line.split()
            if words[:1] in (["segment"], ["section"]):
                in_code = "class=CODE" in words or len(words) > 1 and words[1].endswith("TEXT")
            elif words[:1] == ["extern"] and in_code:
                for symbol in re.findall(r"[\w$@?]+", line.split(None, 1)[1]):
                    place = re.search(r"^([0-9a-f]{4}):[0-9a-f]+[*+]? +" + re.escape(symbol) + r"\r?$",
                                      map_text, re.M | re.I)
                    # a use of this symbol that is not itself followed by its frame
                    unframed = re.compile(r"(?<![\w$])" + re.escape(symbol) + r"(?![\w$])(?!\s+wrt\s)")
                    uses = [u for u in lines if u.split()[:1] != ["extern"] and unframed.search(u)]
                    if place and int(place[1], 16) not in codes and uses:
                        bad.append(f"{source.name}: {symbol}")
    if bad:
        raise SystemExit(f"{name}: data declared external under a code segment: " + ", ".join(bad))


def link_image(image, objects, linker, work, env, mark=True, high=False):
    # HIGH_SEGMENT is "shared" only so that it differs from _LTEXT: segments of the same
    # attributes are put into one object by the linker.
    link_map = work / (image.stem.lower() + ".map")
    lnk = link_map.with_suffix(".lnk")
    lnk.write_text("\n".join((
        "format windows vxd",
        f"name '{image}'",
        f"option nodefaultlibs, eliminate, quiet, offset=0, map='{link_map}'",
        "option description 'RDCU USB enhanced mode (RDC)'",
        "segment _LTEXT preload nondiscardable",
        *((f"segment {HIGH_SEGMENT} preload nondiscardable shared",) if high else ()),
        "segment _LDATA preload nondiscardable",
        "export RDCU_DDB.1",
        *(f"file '{unit}'" for unit in objects),
        "",
    )), encoding="ascii")
    run([linker, "@" + lnk.name], work, env)
    map_text = link_map.read_text(encoding="ascii")
    check_bss(map_text, link_map)
    if ".lib" in map_text.lower():
        raise SystemExit(f"{link_map}: unexpected library in driver link")
    run([*PYTHON, ROOT / "candidate/winusb/buildtools/fixvxd.py", image], work, env)
    if high and not high_object(map_text):
        raise SystemExit(f"{link_map}: no object of {HIGH_SEGMENT}")
    check_externs(sorted((ROOT / "src/win386").glob("*.asm")), map_text, image.name)
    if mark and image.name in SECOND_ARENA_IMAGES:  # before the map takes the image's hash
        mark_second_arena(image, high_object(map_text))
    check_stores(image.read_bytes(), map_text, image.name)
    # the map names the finished image, so that the release check takes no other's
    check = runpy.run_path(str(ROOT / "scripts/check-imports.py"))
    with link_map.open("ab") as out:
        out.write(f"{check['MAP_IMAGE_LINE']}{hashlib.sha256(image.read_bytes()).hexdigest()}\r\n".encode("ascii"))


def check_exact_allowlist(images, lists, maps):
    api = runpy.run_path(str(ROOT / "scripts/check-imports.py"))
    for image in images:
        difference = api["service_difference"](image, lists, maps)
        if difference:
            raise SystemExit(f"{image.name}: allowlist mismatch: {difference}")


def check_service_rows(path, release, api, pinned, kit, expected_count):
    names = set()
    live = live_services(release)
    # a SCAN row is held to its form here too; api is the pinned service tables' reader
    runpy.run_path(str(ROOT / "scripts/check-imports.py"))["parse_list"](path, "all")
    for line in path.read_text(encoding="ascii").splitlines():
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        operand, scope, device, description = line.split(maxsplit=3)
        if device == "SCAN" and scope == "all":
            continue
        name = description.split(",", 1)[0]
        key = (device, name)
        row = pinned.get(key)
        # This local wrapper has no counterpart in the core helpers.
        local = key == ("VMM", "Get_Sys_VM_Handle")
        live_input = key in live
        if key in names or (not local and not live_input and
                            (row is None or not row["have"][release])):
            raise ValueError(f"{path}: unexpected {release} service {device} {name}")
        names.add(key)
        number = 3 if local else live[key] if live_input else row["num"]
        device_id = {**api["DEVICE_IDS"], **INPUT_DEVICE_IDS}[device]
        expected = f"VXD!{device_id:04X}.{number:04X}"
        if scope != "all" or operand.upper() != expected:
            raise ValueError(f"{path}: {name}: expected {expected}, got {operand}")
        if kit:
            ids, tables = kit
            if ids.get(device) != device_id or tables[device].get(name) != number:
                raise ValueError(f"{path}: {name}: {expected} disagrees with the {release} DDK")
    if len(names) != expected_count:
        raise ValueError(f"{path}: expected {expected_count} services, got {len(names)}")


def check_parent_pin(core, pin, objects=None):
    # First-parent history follows the pin's ancestry even through merges.
    history = subprocess.check_output(
        ["git", "--no-optional-locks", "-C", str(objects or core), "rev-list", "--first-parent", pin],
        timeout=30, text=True).splitlines()
    for ancestor in history[1:]:
        try:
            verify_inputs(core, ancestor, PIN_PATHS["core"], objects=objects)
        except ValueError as error:
            reason = str(error)
            if "pinned input inventory differs" not in reason and "modified pinned input" not in reason:
                raise
            print(f"pin parent alteration rejected at {ancestor}: {reason}", flush=True)
            return
    raise ValueError("no first-parent ancestor differs in the pinned inputs")


def check_services(core, include, lists):
    api = runpy.run_path(str(core / "scripts/vxdh-services.py"))
    pinned = {(row["dev"], row["name"]): row for row in api["read_services"]()}
    kits = (
        ("3.0", "win30", os.environ.get("RDCU_WIN30_DDK"), ROOT / "tools/win30ddk/expanded/Vdk1/INCLUDE"),
        ("3.1x", "win31", os.environ.get("RDCU_WIN31_DDK"), ROOT / "tools/win31ddk/WIN31/DDK/386/INCLUDE"),
    )
    for (image, _), (release, kit_name, kit_setting, fallback) in zip(TARGETS, kits):
        folder = Path(kit_setting) if kit_setting else fallback
        kit = None
        if kit_setting or folder.is_dir():
            headers = api["read_kit"](kit_name, folder)
            kit = (api["device_ids"](headers["VMM.INC"]),
                   {dev: {name: num for num, name in api["table"](headers[dev + ".INC"], dev)}
                    for dev in ("VMM", "VTD", "VPICD", "DOSMGR") if dev + ".INC" in headers})
            kit[1].update(read_input_kit(api, folder))
        path = lists / (image.lower() + "-x86.allow")
        count = (11 if release == "3.0" else 12) + len(live_services(release))
        check_service_rows(path, release, api, pinned, kit, count)
        print(f"{image}: {count} service operands checked against the pin"
              + (" and the public DDK" if kit else " (public DDK absent)"), flush=True)
    lines = []
    for row in pinned.values():
        if row["have"]["3.1x"]:
            operand = (api["DEVICE_IDS"][row["dev"]] << 16) | row["num"]
            lines.append(f"%define {row['sym']} 0x{operand:08X}")
    include.write_bytes(("\r\n".join(lines) + "\r\n").encode("ascii"))


def check_helpers(core, compiler, nasm, obj, env, host, suffix):
    work = obj / "helpers"
    work.mkdir(exist_ok=True)
    helpers = core / "hostlib/vxd"
    include = work / "vxdsvc.inc"
    run([*PYTHON, core / "scripts/vxdh-services.py", "gen", include], work, env)
    for _, target in TARGETS:
        target_work = work / target
        target_work.mkdir(exist_ok=True)
        for name in ("rdcvexec", "rdcvclk", "rdcvheap", "rdcvpci", "rdcvlog", "rdcvcom", "rdcvvmm"):
            run([compiler, "-q", "-bt=windows", "-mf", "-s", "-zl", "-ox", "-wx", "-we",
                 "-nt=_LTEXT", "-nc=CODE", "-dRDCV_WIN3", "-dRDCU_VMM_TARGET=" + target,
                 "-i=" + str(helpers), "-fo=" + str(target_work / (name + ".obj")),
                 helpers / (name + ".c")], target_work, env)
        thunks = ["rdcvswt", "rdcvsvc"]
        if target == "0x030A":
            thunks.append("rdcvvtd")
        for name in thunks:
            run([nasm, "-f", "obj", "-DRDCV_WIN3", "-DRDCU_VMM_TARGET=" + target,
                 "-I" + str(work) + os.sep, "-o", target_work / (name + ".obj"),
                 helpers / (name + ".asm")], target_work, env)
        print(f"{target}: pinned executor, clock, heap, PCI, log, COM and VMM helpers and applicable thunks compiled")

    switch = work / "hostswitch.obj"
    run([nasm, "-f", "win32" if host == "nt" else "obj",
         "-I" + str(work) + os.sep, "-o", switch, helpers / "rdcvswt.asm"], work, env)
    if IMAGES_ONLY:
        return
    host_env = dict(env, INCLUDE=str(Path(env["WATCOM"]) / ("h" if host == "nt" else "lh")))
    for suite in ("pump", "defer", "vmm", "switch", "heap", "exec", "clock", "pci", "log"):
        source = core / "tests/host" / f"test_vxd_{suite}.c"
        exe = work / (source.stem + suffix)
        run([compiler.with_name("wcl386" + suffix), "-q", "-bt=" + host, "-l=" + host,
             "-wx", "-we", "-i=" + str(helpers), "-i=" + str(core / "src/include"),
             "-fe=" + str(exe), source, switch],
            work, host_env)
        run([exe], work, host_env)
        print(f"{source.stem}: exit 0", flush=True)


def build_bridge(out, obj, linker, nasm, env):
    """RDCUBTB.386, the VxD with device id 3D34h (design record 0054, section 3): its header,
    and that it calls Get_Sys_VM_Handle and System_Control and nothing else."""
    unit = obj / "rdcubtb.obj"
    run([nasm, "-f", "obj", "-o", unit, ROOT / "src/win386/rdcubtb.asm"], obj, env)
    image = out / "RDCUBTB.386"
    lnk = obj / "rdcubtb.lnk"
    lnk.write_text("\n".join((
        "format windows vxd", f"name '{image}'",
        f"option nodefaultlibs, quiet, offset=0, map='{obj / 'rdcubtb.map'}'",
        "option description 'RDCUBTB USB service for a Bluetooth stack (RDC)'",
        "segment _LTEXT preload nondiscardable", "segment _LDATA preload nondiscardable",
        "export RDCU_BT_DDB.1", f"file '{unit}'", "")), encoding="ascii")
    run([linker, "@" + lnk.name], obj, env)
    run([*PYTHON, ROOT / "candidate/winusb/buildtools/fixvxd.py", image], obj, env)
    check_header(image, 0x3D34, b"RDCUBTB ")
    data = image.read_bytes()
    called = sorted({struct.unpack_from("<I", data, at + 2)[0]
                     for at in range(len(data) - 5) if data[at:at + 2] == b"\xcd\x20"})
    if called != [0x00010003, 0x00010093]:
        raise SystemExit(f"{image.name}: calls {[hex(n) for n in called]}")
    print(f"{image.name}: {image.stat().st_size} bytes", flush=True)


def build_test_client(out, obj, linker, nasm, env):
    """RDCUBTT.386, the test client of the bridge (tests/win386/btguest.asm). Test code."""
    unit = obj / "btguest.obj"
    # not run(): --images-only leaves out what is under tests, and this is asked for
    subprocess.run([str(nasm), "-f", "obj", "-o", str(unit), str(ROOT / "tests/win386/btguest.asm")],
                   cwd=obj, env=env, check=True, timeout=120)
    image = out / "RDCUBTT.386"
    lnk = obj / "btguest.lnk"
    lnk.write_text("\n".join((
        "format windows vxd", f"name '{image}'",
        f"option nodefaultlibs, quiet, offset=0, map='{obj / 'btguest.map'}'",
        "segment _LTEXT preload nondiscardable", "segment _LDATA preload nondiscardable",
        "export RDCU_BTT_DDB.1", f"file '{unit}'", "")), encoding="ascii")
    run([linker, "@" + lnk.name], obj, env)
    run([*PYTHON, ROOT / "candidate/winusb/buildtools/fixvxd.py", image], obj, env)
    print(f"{image.name}: {image.stat().st_size} bytes", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    altpar.add_arguments(parser, default=1)
    parser.add_argument("--watcom", type=Path, required=True)
    parser.add_argument("--nasm", required=True)
    parser.add_argument("--core-dir", type=Path,
                        default=Path(os.environ.get("RDCU_CORE", ROOT.parent / "rdc-usb-core")))
    parser.add_argument("--class-dir", type=Path,
                        default=Path(os.environ.get("RDCU_CLASS", ROOT.parent / "rdc-usb-function-drivers")))
    parser.add_argument("--core-archive", type=Path,
                        help="git archive of the pinned commit, when core-dir is its extracted tree")
    parser.add_argument("--core-objects", type=Path,
                        help="local Git repository holding the named core commit for --core-archive")
    parser.add_argument("--class-archive", type=Path,
                        help="git archive of the pinned commit, when class-dir is its extracted tree")
    parser.add_argument("--class-objects", type=Path,
                        help="local Git repository holding the named class commit for --class-archive")
    parser.add_argument("--obj", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--package-dir", type=Path,
                        help="package headers generated by the combined src build")
    parser.add_argument("--trace", action="store_true",
                        help="emit E9 startup markers in a separate diagnostic build")
    parser.add_argument("--transfer-test", action="store_true",
                        help="the images with their figures on port E9h, for the diagnostic DOS shell")
    parser.add_argument("--skip-c", action="store_true",
                        help="skip only the C dispatch in a trace build")
    parser.add_argument("--test-hold", action="store_true",
                        help="with --transfer-test: the images that hold back what a guest reading names "
                             "at 0040:00F0 (rdcuvexe.h); never shipped")
    parser.add_argument("--poison", action="store_true",
                        help="the test-only E4 probe of a second start in a separate build")
    parser.add_argument("--bt", action="store_true",
                        help="build the bridge for a Bluetooth stack into both images, and "
                             "RDCUBTB.386 (design record 0054); into another --out than out\\win")
    parser.add_argument("--bt-any", action="store_true",
                        help="with --bt: the bridge keeps any device, and the "
                             "test client RDCUBTT.386 (tests\\win386\\btguest.asm)")
    parser.add_argument("--part", action="append", default=[], choices=sorted(PART_UNITS),
                        help="link an optional part into both images")
    parser.add_argument("--images-only", action="store_true",
                        help="with --transfer-test: link the images for a guest without the host suites")
    args = parser.parse_args()
    for units in NORMAL_UNITS.values():
        units.update(Path(name).stem for part in args.part for name in PART_CLASS_UNITS.get(part, ()))
    if "serial" in args.part and os.environ.get("RDCU_API_V09") == "0":
        parser.error("--part serial is interface 0.9's layout: not in a 0.8 comparison image")
    if args.images_only and not args.transfer_test:
        parser.error("--images-only requires --transfer-test")
    if args.test_hold and not args.images_only:
        parser.error("--test-hold requires --transfer-test --images-only")
    global IMAGES_ONLY
    IMAGES_ONLY = args.images_only
    jobs = altpar.jobs_from(args)
    if args.skip_c and not args.trace:
        parser.error("--skip-c requires --trace")
    if args.poison and (args.trace or args.transfer_test):
        parser.error("--poison is a build of its own, without --trace or --transfer-test")
    normal = not (args.trace or args.transfer_test or args.poison)

    if bool(args.core_objects) != bool(args.core_archive):
        parser.error("--core-archive and --core-objects must be supplied together")
    if bool(args.class_objects) != bool(args.class_archive):
        parser.error("--class-archive and --class-objects must be supplied together")

    watcom = args.watcom.resolve()
    obj = args.obj.resolve()
    out = args.out.resolve()
    if args.trace and not args.package_dir:
        parser.error("--trace needs the staged DOS build's --package-dir")
    if not normal or args.bt_any:
        shipped = ROOT / "out"
        if any(path == shipped or shipped in path.parents for path in (obj, out)):
            parser.error(f"diagnostic builds require object and image directories outside the shipped out directory")
    nasm_bt, cc_bt, bt_sources = [], [], ()
    if args.bt:
        if out == (ROOT / "out/win").resolve():
            parser.error("--bt writes another pair of images: give an --out other than out\\win")
        nasm_bt, cc_bt, bt_sources = ["-DRDCU_WIN386_BT"], ["-dRDCU_WIN386_BT"], BT_SOURCES
        for _, target in TARGETS:
            NORMAL_UNITS[target].update("{stem}-" + source.stem for source in bt_sources)
    if args.bt_any:
        if not args.bt:
            parser.error("--bt-any requires --bt")
        cc_bt = [*cc_bt, "-dRDCU_BT_TEST_ANY"]
    nasm_trace = []
    if args.trace:
        nasm_trace = ["-DRDCU_VXD_TRACE", f"-DRDCU_VXD_SKIPC={int(args.skip_c)}"]
    cc_trace = ["-dRDCU_VXD_TRACE"] if args.trace else []
    nasm_transfer = ["-DRDCU_TEST_TRANSFER"] if args.transfer_test else []
    cc_transfer = ["-dRDCU_TEST_TRANSFER"] if args.transfer_test else []
    if args.test_hold:
        nasm_transfer.append("-DRDCU_TEST_HOLD")
        cc_transfer.append("-dRDCU_TEST_HOLD")
    nasm_poison = ["-DRDCU_VXD_POISON"] if args.poison else []
    cc_poison = ["-dRDCU_VXD_POISON"] if args.poison else []
    lists = ROOT / "scripts/imports"
    windows = os.name == "nt"
    bin_dir = watcom / ("binnt64" if windows else "binl64")
    suffix = ".exe" if windows else ""
    nasm = Path(args.nasm).resolve() if Path(args.nasm).is_file() else args.nasm
    env = dict(os.environ, WATCOM=str(watcom), INCLUDE=str(watcom / ("h" if windows else "lh")))
    env["PATH"] = str(bin_dir) + os.pathsep + env["PATH"]
    obj.mkdir(parents=True, exist_ok=True)
    out.mkdir(parents=True, exist_ok=True)
    core = args.core_dir.resolve()
    classes = args.class_dir.resolve()
    pin = read_pin(ROOT / "src/dos/core.commit")
    class_pin = read_pin(ROOT / "src/dos/class.commit")
    package = args.package_dir.resolve() if args.package_dir else obj
    package_header = package / "rdcupkg.h"
    try:
        files = PACKAGE["prepare_package"](package, supplied=bool(args.package_dir),
                                           transfer_test=args.transfer_test)
        package_id = PACKAGE["package_bytes"](files["rdcupkg.h"])
        verify_inputs(core, pin, PIN_PATHS["core"], args.core_archive, args.core_objects)
        check_parent_pin(core, pin, args.core_objects)
        verify_inputs(classes, class_pin, PIN_PATHS["class"],
                      args.class_archive, args.class_objects)
        patterns = (ROOT / "scripts/rdcucore.txt").read_text(encoding="ascii").splitlines()
        core_units = inventory(core, [line for line in patterns if line and not line.startswith("#")])
        class_units = inventory(classes, [*CLASS_UNITS, *(name for part in args.part
                                                          for name in PART_CLASS_UNITS.get(part, ()))])
        contract, settings_count = host_layout(core)
        # The shell's resident offsets come from the assembled shell. The combined build
        # writes them beside the package files and holds them to the built shell.
        if args.package_dir:
            PACKAGE["read_locator"](package)
        else:
            PACKAGE["prepare_locator"](package, nasm, contract, settings_count, args.transfer_test)
        check_services(core, obj / "vxdsvc.inc", lists)
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error)) from error
    if args.test_hold:
        # The probe's own services (src/vxd/rdcuvprb.c), in lists of this build alone.
        held = obj / "hold-lists"
        held.mkdir(exist_ok=True)
        for name, target in TARGETS:
            listed = name.lower() + "-x86.allow"
            (held / listed).write_text((lists / listed).read_text(encoding="ascii") + HOLD_SERVICES[target], encoding="ascii")
        lists = held
    if (contract, settings_count) != (51, 13):
        raise SystemExit(f"{core}: expected contract 0.51 with thirteen settings, got {contract:#x} with {settings_count} settings")
    helpers = obj / "core"
    helpers.mkdir(exist_ok=True)
    for name in ("rdcvlib.h", "rdcvcpu.h", "rdcvtime.h", "rdcvheap.h",
                 "rdcvexec.c", "rdcvswt.asm"):
        shutil.copyfile(core / "hostlib/vxd" / name, helpers / name)
    shutil.copyfile(core / "src/include/rdcuhost.h", helpers / "rdcuhost.h")
    core_headers = core / "src/include"
    compiler = bin_dir / ("wcc386" + suffix)
    check_helpers(core, compiler, nasm, obj, env, "nt" if windows else "linux", suffix)
    added = dict(part_sources(args.part, classes))
    for units in NORMAL_UNITS.values():
        units.update("{stem}-" + source.stem for source in added)
    inventory_objects = {
        target: compile_inventory(compiler, obj, env, core, classes, target, core_units, class_units)
        for _, target in TARGETS
    }
    for units in NORMAL_UNITS.values():
        units.update({unit.stem.lower() for unit in core_units} - EMPTY_UNITS)
    # Allow the full suite time to finish or report an individual copy's deadline.
    beside = Beside()
    model_variant = ["--transfer-test"] if args.transfer_test else []
    beside.run([*PYTHON, ROOT / "tests/win386/vxdalter.py", *model_variant,
         "--wcl", bin_dir / ("wcl386" + suffix), "--host", "nt" if windows else "linux",
         "--core", core_headers, "--package", package, "--nasm", nasm,
         "--work", obj / "model", "--jobs", jobs], obj, env,
        timeout=altpar.scaled_timeout(2400))
    entry_defines = [*nasm_trace, *nasm_poison, *nasm_bt, "-I" + str(package) + os.sep, f"-DRDCU_CONTRACT={contract}"]
    entry_source = ROOT / "src/win386/rdcuent.asm"
    entry = obj / "rdcuent.obj"
    run([*PYTHON, ROOT / "tests/win386/entryseg.py", entry_source, obj / "preclear"], obj, env)
    run([nasm, "-f", "obj", *entry_defines, "-o", entry, entry_source], obj, env)
    ddb_model = runpy.run_path(str(ROOT / "tests/win386/vxdalter.py"))
    ddb_work = obj / "readonly-ddb"
    altered = ddb_model["readonly_ddb"](entry_source, ddb_work)
    altered_entry = ddb_work / entry.name
    run([nasm, "-f", "obj", *entry_defines, "-o", altered_entry, altered], ddb_work, env)
    linker = bin_dir / ("wlink" + suffix)
    short_work = obj / "short-clear"
    if not (args.trace or args.poison):
        short_work.mkdir(exist_ok=True)
        short_source = short_work / entry_source.name
        source = entry_source.read_text(encoding="ascii")
        if source.count("add edi, 4") != 1:
            raise SystemExit("Expected one BSS bound adjustment")
        short_source.write_text(source.replace("add edi, 4", "sub edi, 4"), encoding="ascii")
        short_entry = short_work / entry.name
        run([nasm, "-f", "obj", *entry_defines, "-o", short_entry, short_source], short_work, env)
    bss_end = obj / "rdcubss.obj"
    switch = obj / "rdcvswt.obj"
    run([nasm, "-f", "obj", "-o", bss_end, ROOT / "src/win386/rdcubss.asm"], obj, env)
    run([nasm, "-f", "obj", "-I" + str(obj) + os.sep, "-o", switch,
         helpers / "rdcvswt.asm"], obj, env)
    beside.run([*PYTHON, ROOT / "tests/win386/hostalt.py",
         "--wcl", bin_dir / ("wcl386" + suffix), "--host", "nt" if windows else "linux",
         "--core", helpers, "--core-tree", core, "--class-tree", classes, "--switch", switch, "--work", obj / "hostmodel"],
        obj, env, timeout=altpar.scaled_timeout(altpar.PROGRAM_TIMEOUT))
    # the camera part's model, built or not as a part (record 0036, section 13)
    camera_model = obj / "vcammodel"
    camera_model.mkdir(exist_ok=True)
    camera_exe = camera_model / ("vcammod" + suffix)
    run([bin_dir / ("wcl386" + suffix), "-q", "-bt=" + ("nt" if windows else "linux"),
         "-l=" + ("nt" if windows else "linux"), "-wx", "-we", "-dRDCU_ON_CONTRACT", "-dRDCU_CAM_GLUE",
         *("-i=" + str(folder) for folder in (ROOT / "src/include", ROOT / "src/common", ROOT / "src/adapt",
                                              ROOT / "src/vxd", ROOT / "src/dos", classes / "src/include",
                                              classes / "src/common", classes / "src/class/video",
                                              core / "src/include", helpers)),
         "-fe=" + camera_exe.name, ROOT / "tests/win386/vcammod.c"], camera_model, env)
    if not IMAGES_ONLY:                 # its compile is one of the runs left out
        run([camera_exe], camera_model, env)
    # and its streams, over the pinned video core and the part's page allocator
    stream_exe = camera_model / ("vcamrun" + suffix)
    run([bin_dir / ("wcl386" + suffix), "-q", "-bt=" + ("nt" if windows else "linux"),
         "-l=" + ("nt" if windows else "linux"), "-wx", "-we", "-k1000000", "-dRDCU_ON_CONTRACT", "-dRDCU_CAM_GLUE",
         *("-i=" + str(folder) for folder in (ROOT / "src/include", ROOT / "src/common", ROOT / "src/adapt",
                                              ROOT / "src/vxd", ROOT / "src/dos", classes / "src/include",
                                              classes / "src/common", classes / "src/class/video",
                                              core / "src/include", helpers)),
         "-fe=" + stream_exe.name, ROOT / "tests/win386/vcamrun.c",
         *(ROOT / name for name in ("src/common/rdcucamg.c", "src/common/rdcucamp.c",
                                    "src/common/rdcucamh.c", "src/vxd/rdcuvpol.c",
                                    "src/vxd/rdcuvpart.c")),
         classes / "src/class/video/rdcuvdco.c", classes / "src/common/rdcuclut.c"], camera_model, env)
    if not IMAGES_ONLY:
        run([stream_exe], camera_model, env)
    beside.run([*PYTHON, ROOT / "tests/win386/poisonalt.py", "--wcl", bin_dir / ("wcl386" + suffix),
         "--host", "nt" if windows else "linux", "--work", obj / "poisonmodel"], obj, env,
        timeout=altpar.scaled_timeout(altpar.PROGRAM_TIMEOUT))
    # the NVMe part (record 0010, section 25): its host on the controller model, and its altered copies
    nvm_work = obj / "nvmemodel"
    nvm_work.mkdir(parents=True, exist_ok=True)
    nvm_cc = [bin_dir / ("wcl386" + suffix), "-q", "-bt=" + ("nt" if windows else "linux"),
              "-l=" + ("nt" if windows else "linux"), *(() if windows else ("-s",))]
    nvm_inc = ["-i=" + str(core / "src/include"), "-i=" + str(helpers),
               *("-i=" + str(ROOT / folder) for folder in ("src/include", "src/dos", "src/common", "src/nvme",
                                                             "src/vxd", "tests/nvme"))]
    nvm_sources = [ROOT / "tests/win386/vnvmmod.c", ROOT / "tests/nvme/nvmodel.c",
                   *(ROOT / "src/nvme" / name for name in ("rdcunvb.c", "rdcunvc.c", "rdcunvs.c"))]
    nvm_exe = nvm_work / ("vnvmmod" + suffix)
    run([*nvm_cc, *nvm_inc, "-wx", "-we", "-fo=" + str(nvm_work) + os.sep, "-fe=" + str(nvm_exe), *nvm_sources], obj, env)
    run([nvm_exe], obj, env)
    beside.run([*PYTHON, ROOT / "tests/win386/vnvmalt.py", "--jobs", jobs, "--src", ROOT, "--work", nvm_work / "altered",
         "--", *nvm_cc, "-i={dir}", *nvm_inc, "-w0", "-fo={dir}" + os.sep, "-fe={exe}", *nvm_sources], obj, env,
        timeout=altpar.scaled_timeout(600))
    beside.run([*PYTHON, ROOT / "tests/win386/stopalt.py",
         "--wcl", bin_dir / ("wcl386" + suffix), "--host", "nt" if windows else "linux",
         "--core", core, "--class-tree", classes, "--switch", obj / "helpers/hostswitch.obj",
         "--work", obj / "stopmodel"], obj, env, timeout=altpar.scaled_timeout(600))
    beside.run([*PYTHON, ROOT / "tests/win386/diskalt.py",
         "--wcl", bin_dir / ("wcl386" + suffix), "--host", "nt" if windows else "linux",
         "--core", core, "--class-tree", classes, "--switch", obj / "helpers/hostswitch.obj",
         "--work", obj / "diskmodel", "--jobs", jobs], obj, env, timeout=altpar.scaled_timeout(900))
    beside.run([*PYTHON, ROOT / "tests/win386/irqalt.py",
         "--wcl", bin_dir / ("wcl386" + suffix), "--host", "nt" if windows else "linux",
         "--core", core, "--work", obj / "irqmodel"], obj, env, timeout=altpar.scaled_timeout(900))
    beside.finish()
    arith = obj / "rdcuar32.obj"
    run([nasm, "-f", "obj", "-DRDCU_AR_SEG=_LTEXT", "-o", arith, ROOT / "src/common/rdcuar32.asm"], obj, env)
    images = []
    for name, target in TARGETS:
        image = out / name
        stem = image.stem.lower()
        services = obj / (stem + "-vmm.obj")
        run([nasm, "-f", "obj", "-DRDCU_VMM_TARGET=" + target, *nasm_trace, *nasm_transfer, "-o", services,
             ROOT / "src/win386/rdcuvmm.asm"], obj, env)
        objects = [entry, services, switch, arith]
        clock_sources = [core / "hostlib/vxd" / name for name in ("rdcvclk.c", "rdcvcom.c")]
        if target == "0x0300":
            clock_sources.append(ROOT / "src/win386/rdcuvtim.c")
        else:
            vtd = obj / "rdcvvtd.obj"
            run([nasm, "-f", "obj", "-I" + str(obj) + os.sep, "-o", vtd,
                 core / "hostlib/vxd/rdcvvtd.asm"], obj, env)
            objects.append(vtd)
        for source in (ROOT / "src/vxd/rdcuvxd.c", ROOT / "src/vxd/rdcuvexe.c",
                       *clock_sources,
                       *LIVE_SOURCES, *bt_sources, core / "hostlib/vxd/rdcvvmm.c",
                       core / "hostlib/vxd/rdcvheap.c", core / "hostlib/vxd/rdcvpci.c",
                       ROOT / "src/win386/rdcuvmou.c", ROOT / "src/win386/rdcuvkbd.c",
                       *((ROOT / "src/win386/rdcupsn.c",) if args.poison else ()),
                       *((ROOT / "src/vxd/rdcuvprb.c",) if args.test_hold else ()),
                       *added,
                       helpers / "rdcvexec.c"):
            # a part's units from either repository, its class units among them
            high = target == "0x0300" and added.get(source) in HIGH_PARTS
            unit = obj / (stem + "-" + source.stem + ".obj")
            control_rename = []
            if args.trace and source.stem == "rdcuvxd":
                control_rename = ["-drdcu_vxd_control=rdcu_vxd_control_c"]
            class_flags = ["-dRDCU_POLL_CLASSES", "-dRDCU_API_VXD", "-dRDCUMS_TAKE_LOST", "-i=" + str(ROOT / "src/adapt"),
                           "-i=" + str(ROOT / "src/vxd"),
                           *("-i=" + str(classes / folder) for folder in CLASS_PATHS),
                           *("-i=" + str(classes / folder) for part in args.part
                             for folder in PART_CLASS_PATHS.get(part, ())),
                           *(flag for part in args.part for flag in PART_BUILD_FLAGS.get(part, ()))]
            part_flags = []
            if source in added:
                part_flags = [*PART_FLAGS.get(added[source], ()),
                              *("-i=" + str(classes / folder)
                                for folder in (*PART_CLASS_FOLDERS.get(added[source], ()),
                                             *PART_PLACED_FOLDERS.get(added[source], ())))]
            if source.stem == "rdcuvpsw":      # the core's switchover, its own header
                class_flags.append("-i=" + str(core / "src/common"))
            run([bin_dir / ("wcc386" + suffix), "-q", "-bt=windows", "-mf", "-s", "-zl", "-zm",
                 *optimised(target), "-wx", "-we", "-nt=" + (HIGH_SEGMENT if high else "_LTEXT"),
                 "-nc=CODE", "-i=" + str(core_headers),
                 "-i=" + str(helpers), "-i=" + str(package),
                 "-i=" + str(ROOT / "src/include"), "-i=" + str(ROOT / "src/dos"),
                 "-i=" + str(ROOT / "src/win386"), "-i=" + str(ROOT / "src/common"), "-i=" + str(ROOT / "src/nvme"),
                 "-dRDCU_WIN386_INPUT", "-dRDCU_TRANSFER_POOL",
                 *("-dRDCU_PART_" + part.upper() for part in args.part),
                 "-fi=" + str(package_header),
                 "-dRDCU_VMM_TARGET=" + target, "-dRDCV_WIN3", *class_flags, *cc_trace, *cc_transfer,
                 *part_flags, *cc_poison, *cc_bt, *control_rename, "-fo=" + str(unit), source], obj, env)
            objects.append(unit)

        objects.extend(inventory_objects[target])
        objects.append(bss_end)
        # a bridge or test client that an earlier build left in this folder belongs to other images
        for stale, built in (("RDCUBTB.386", args.bt), ("RDCUBTT.386", args.bt_any or (args.bt and args.transfer_test))):
            if not built:
                (out / stale).unlink(missing_ok=True)
        high = target == "0x0300" and any(part in HIGH_PARTS for part in args.part)
        link_image(image, objects, linker, obj, env, high=high)
        # every class row this image registers has its place in the table (rdcuclcb.h)
        runpy.run_path(str(ROOT / "scripts/check-class-rows.py"))["hold"](image.name, bin_dir / ("wdis" + suffix), objects)
        check_header(image)
        map_text = (obj / (stem + ".map")).read_text(encoding="ascii")
        check_arena_alterations(image, high_object(map_text))
        kb = check_memory(image, parts=args.part)
        try:
            check_memory(image, kb - 1, parts=args.part)
        except SystemExit as error:
            print(f"rejected: {error}")
        else:
            raise SystemExit(f"{image.name}: an image past its largest size was accepted")
        check_mouse_pm_alterations(image, map_text)
        check_file_backed(image, map_text)
        if normal:
            check_normal_link(image, map_text, target, objects)
            check_alterations(image, map_text, target, objects, obj / "release-alter")
        elif not PACKAGE["diagnostic_writes"](image.read_bytes()):
            # The release check finds a diagnostic image among the normal ones by this marker.
            raise SystemExit(f"{image.name}: diagnostic image without the marker the release check reads")
        check_one_hook(image, image.read_bytes())
        hooked = image.read_bytes()
        for other in (hooked.replace(bytes.fromhex("b8 24 00 00 00 be"), bytes.fromhex("b8 2f 00 00 00 be")),
                      hooked + bytes.fromhex("cd 20 41 00 01 00")):
            try:
                check_one_hook(image, other)
            except SystemExit:
                continue
            raise SystemExit(f"{image.name}: the interrupt hook check accepted an altered image")
        if not (args.trace or args.poison):
            check_dispatch(image, map_text)
            shortened = short_work / image.name
            link_image(shortened, [short_entry, *objects[1:]], linker, short_work, env)
            try:
                check_dispatch(shortened, (short_work / (stem + ".map")).read_text(encoding="ascii"))
            except SystemExit as error:
                if "linked BSS clear has wrong bounds" not in str(error):
                    raise
                print(f"{image.name}: shortened linked clear rejected (exit 1)")
            else:
                raise SystemExit(f"{image.name}: shortened linked clear was accepted")
        data = image.read_bytes()
        stamp = linked_symbol(data, map_text, "RDCU_DDB", delta=80)
        identity = bytes.fromhex(pin + class_pin) + struct.pack("<I", contract)
        if data[stamp:stamp + len(identity)] != identity:
            raise SystemExit(f"{image.name}: linked pins or contract differ")
        stamp = linked_symbol(data, map_text, "_rdcu_vxd_package")
        if data[stamp:stamp + 32] != package_id:
            raise SystemExit(f"{image.name}: linked package ID differs from {package_header}")
        images.append(image)

        altered_image = ddb_work / image.name
        # unmarked: the mark makes every object writable, and this check is of the linker
        link_image(altered_image, [altered_entry, *objects[1:]], linker, ddb_work, env, mark=False)
        ddb_model["expect_readonly_rejection"](altered_image, check_header)

    if images[0].name.upper().startswith("RDCUW30"):
        # The 3.0 image runs from pages of its own behind a resident stub, and mkstub.py holds
        # what stays in Windows' areas. Made once here for its own checks and figures;
        # selfreloc.py makes the file that ships.
        stub = runpy.run_path(str(ROOT / "scripts/mkstub.py"))
        stub["convert"](images[0], images[0].read_bytes(), nasm, test=True)
    if not args.trace:
        checker = [*PYTHON, ROOT / "scripts/check-imports.py", "--lists", lists, "--maps", obj]
        run([*checker, "--self-test", "--work", obj / "importtest", *images], obj, env)
        run([*checker, *images], obj, env)
        check_exact_allowlist(images, lists, obj)
        late = obj / "importtest" / TARGETS[0][0]
        late.parent.mkdir(exist_ok=True)        # the self-test makes it, which --images-only leaves out
        checker_api = runpy.run_path(str(ROOT / "scripts/check-imports.py"))
        checker_api["plant_le_call"](str(images[0]), str(late), "VXD!0005.0007")
        def expect_import_rejection(image, reason):
            result = subprocess.run([*map(str, checker), str(image)], cwd=obj, env=env,
                                    capture_output=True, text=True, timeout=120)
            if result.returncode != 1 or reason not in result.stdout:
                raise SystemExit(f"Expected {reason}: {result.stdout}{result.stderr}")
            print(f"{image.name}: rejected {reason} (exit 1)")

        expect_import_rejection(late, "VXD!0005.0007")
        runtime_dir = obj / "importtest" / "runtime"
        runtime_dir.mkdir(exist_ok=True)
        runtime = runtime_dir / images[0].name
        data = bytearray(images[0].read_bytes())
        le, = struct.unpack_from("<I", data, 0x3C)
        struct.pack_into("<I", data, le + 0x74, 1)
        runtime.write_bytes(data)
        expect_import_rejection(runtime, "an import module table")
    if args.bt:
        run([*PYTHON, ROOT / "tests/win386/btalt.py", "--wcl", bin_dir / ("wcl386" + suffix),
             "--host", "nt" if windows else "linux", "--work", obj / "btmodel"], obj, env,
            timeout=altpar.scaled_timeout(altpar.PROGRAM_TIMEOUT))
        build_bridge(out, obj, linker, nasm, env)
        if args.bt_any or args.transfer_test:
            build_test_client(out, obj, linker, nasm, env)
    if IMAGES_ONLY:
        # A guest takes these files as they are, and with the linked fixup records Windows
        # refuses them. The full build ends with this step (record 0056); it fails here
        # when the loader's tables stay over their limit.
        for image in images:
            run([*PYTHON, ROOT / "scripts/selfreloc.py", "--nasm", nasm, "--keep", obj / "linked",
                 "--map", obj / (image.stem.lower() + ".map"), "--limit", str(LOADER_LIMIT[image.name]), image], obj, env)
    for image in images:
        print(f"{image.name}: {image.stat().st_size} bytes")


if __name__ == "__main__":
    try:
        main()
    finally:
        if Beside.last:
            Beside.last.finish()
