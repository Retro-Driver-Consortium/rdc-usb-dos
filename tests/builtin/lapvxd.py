#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""lapvxd.py - RDCULAP.386's host on lapvxd.c's model (design record 0060, section 13): each
scenario as it is, then again with each fault struck at each step of its port accesses, and
altered copies of the driver, one rule undone in each, which must fail.

    python3 lapvxd.py --winhid DIR --platform DIR --work DIR [--stride N] [--jobs N]
                      [--only SCENARIO] [--fault NAME] [--no-sweep]

Linux or WSL with a gcc that has -m32. Test code, not a driver of this project; written new
in rdc-usb-dos."""

import argparse
from multiprocessing import Pool
from pathlib import Path
import shutil
import subprocess
import sys

REPO = Path(__file__).resolve().parents[2]
VXD = REPO / "src" / "builtin" / "vxd"
FAMILIES = ("ALPS_V1 ALPS_V3_V5 ALPS_V4 ALPS_V6 ALPS_V7 ALPS_V8 SYN_OLD ELAN_V1 FOCALTECH CYPRESS "
            "SENTELIC LIFEBOOK BYD VMMOUSE").split()
UNITS = "synaptics alps_v3 alps_v7 mouse alps_v1 alps_v4 alps_v6 alps_v8 synold elan_v1 focaltech cypress sentelic lifebook byd vmmouse ps2opt tpoint".split()
SCENARIOS = ("plain", "lost", "dos", "late", "lateoff", "lateshut", "failed", "crash", "critical", "i2c", "i2conly", "pause", "alone", "deaf", "clock")
FAULTS = ("key", "keys", "stuck5", "stuck30", "stuck300", "stuck2000", "silent", "noreset", "late", "lateonce", "padreset")

# A controller that stands still with a byte of the pad in it, while the port is given back to
# another driver found late: the driver lets no interrupt in until it goes on. A limit, kept
# here so that it is seen where else it comes, or if it goes.
STANDS = (("lateshut", "stuck300"), ("lateshut", "stuck2000"))


def build(args, work, vxd=VXD):
    work.mkdir(parents=True, exist_ok=True)
    core = Path(args.winhid) / "src" / "core"
    plat = Path(args.platform)
    ps2, host = core / "ps2", plat / "src" / "host" / "9x"
    flags = ["gcc", "-m32", "-O1", "-g", "-w", "-std=gnu99", "-fno-strict-aliasing", "-fcommon", "-fno-builtin", "-U_FORTIFY_SOURCE", "-D__cdecl=", "-DPS2_DOS9X",
             "-DPS2_DOS9X_VXD", "-DWH_PS2_HOST_SEND_ONCE", "-include", str(vxd / "rdculavl.h")]
    flags += ["-DPS2_FAM_%s=0" % f for f in FAMILIES]
    flags += ["-I%s" % p for p in (vxd, REPO / "src/builtin/dos", Path(args.winhid) / "src/include",
                                   plat / "src/common/winusb9x", plat / "include", host / "inc", host / "vxd",
                                   plat / "src/input/ps2tp", Path(args.winhid) / "src/vxd", ps2 / "dos9x", ps2)]
    jobs = [(vxd / (n + ".c"), n, []) for n in ("rdculavh", "rdculavd", "rdculavt", "rdculavp")]
    jobs += [(core / "engine/dos9x/ptp.c", "ptp", []),
             (ps2 / "dos9x/ps2.c", "ps2", ["-Dkbc_begin=lap_kbc_begin", "-Dvpicd_virtualize=lap_irq_acquire",
                                           "-Dvpicd_force_default=lap_irq_keep", "-Dvmm_hook_v86_int=lap_hook_kept"]),
             (ps2 / "dos9x/kbc.c", "kbc", ["-DLAP_PORTS"]), (ps2 / "dos9x/ps2tp.c", "ps2tp", ["-DS4_STATIC"]),
             (ps2 / "ps2.c", "ps2pad", []), (REPO / "tests/builtin/lapvxd.c", "lapvxd", []),
             (REPO / "tests/builtin/lapvxdl.c", "lapvxdl", [])]
    jobs += [(ps2 / (u + ".c"), u, []) for u in UNITS]
    for source, name, extra in jobs:
        subprocess.run(flags + extra + ["-c", str(source), "-o", str(work / (name + ".o"))], check=True)
    exe = work / "lapvxd"
    subprocess.run(["gcc", "-m32", "-o", str(exe)] + [str(work / (n + ".o")) for _, n, _ in jobs], check=True)
    return exe


def one(job):
    try:
        done = subprocess.run([str(x) for x in job], capture_output=True, text=True, timeout=60)
        out = done.stdout.strip().splitlines()[-1] if done.stdout.strip() else ""
        if not out.startswith("FAIL") and done.returncode:
            out = "FAIL ended by %d" % done.returncode
    except subprocess.TimeoutExpired:
        out = "FAIL no end"
    return job[1:], out


CLIENT = ("context", "refused", "size-44", "size-76", "size-84", "size-92", "short", "wrong-version", "missing-entry",
          "retry-last", "retry-exhausted", "retry-keyboard", "held", "notice-reuse", "notice-nested", "notice-suspend",
          "notice-overflow", "notice-shutdown")


def client(args, work, text=None):
    """The I2C client (lapvxi.c); the cases that fail, or with TEXT those of an altered copy."""
    work.mkdir(parents=True, exist_ok=True)
    source = VXD / "rdculavi.c"
    if text:
        source = work / "rdculavi.c"
        source.write_text(text)
    win, plat = Path(args.winhid) / "src", Path(args.platform)
    flags = ["gcc", "-m32", "-O1", "-w", "-std=gnu99", "-fno-strict-aliasing", "-fcommon", "-fno-builtin", "-U_FORTIFY_SOURCE",
             "-D__cdecl=", "-DPKG_HID", "-DWIN9X", "-DRDCH_DOS_MODULE", "-DHID_I2C_ASK_FIRST", "-DHID_I2C_MODULE_KBD", "-DRDCH_MOD_TEST", "-D__watcall=",
             "-include", str(VXD / "rdculavl.h")]
    flags += ["-I%s" % p for p in (work, VXD, REPO / "src/builtin/dos", REPO / "src/builtin/dos/mod", win / "include", win / "vxd",
                                   plat / "src/input/ps2tp", win / "core/hid", win / "core/calib", win / "core/store", win / "core/touch/host",
                                   plat / "include", plat / "src/host/9x/inc", plat / "src/host/9x/vxd",
                                   plat / "src/common/winusb9x", plat / "src/i2c/i2chid")]
    subprocess.run([sys.executable, "-I", "-B", str(REPO / "scripts/check-builtin-mod.py"), args.winhid,
                    str(work / "rdchmod11.inc")], check=True)
    exe = work / "lapvxi"
    subprocess.run(flags + ["-o", str(exe), str(REPO / "tests/builtin/lapvxi.c"), str(source)], check=True)
    return [c for c in CLIENT if subprocess.run([str(exe), c], capture_output=True, timeout=60).returncode]


I = "rdculavi.c"
ALTERED_CLIENT = (
    ("no read from another machine", "(reading_held || system_context())", "system_context()"),
    ("the timeout's read from an interrupt", " || lap_hwint_depth || bus_context", " || bus_context"),
    ("the bus given up though a keyboard waits for it", " && !lap_keys_wanted()", ""),
    ("the bus from another machine", " && vmm_cur_vm() == system_vm", ""),
    ("the bus from an interrupt", " && !lap_hwint_depth", ""),
    ("no fence behind a revocation", "                ++fenced;\n", ""),
    ("a notice lost in silence", "            notices_lost = 1;\n", ""),
    ("an answer read across a revocation believed", "    return rn && epoch != fence_epoch ? I2C_IF_NOT_READY : result;", "    return result;"),
    ("the end of a suspend not passed on", "            hid_i2c_again();\n", ""),
    ("the devices set up again at every poll", "            again = 0;\n", ""),
    ("a short table taken", "bus->size >= I2C_BUS_MIN", "bus->size"),
    ("a platform with input of its own", " && !(caps & (PLAT_CAP_INPUT | PLAT_CAP_INTREE_I2C))", ""),
)


KEYS = ("wish", "keys", "full", "repeat", "machine", "message", "ended", "lights", "end")


def keyboard(work, text=None):
    """The keyboard's part (lapvxy.c), with the queue RDCUENH.386 uses."""
    work.mkdir(parents=True, exist_ok=True)
    source = VXD / "rdculavy.c"
    if text:
        source = work / "rdculavy.c"
        source.write_text(text)
    flags = ["gcc", "-m32", "-O1", "-w", "-std=gnu99", "-fno-strict-aliasing", "-D__cdecl=", "-DRDCU_WIN386_INPUT"]
    flags += ["-I%s" % p for p in (VXD, REPO / "src/win386", REPO / "src/common", REPO / "src/dos", REPO / "src/include")]
    exe = work / "lapvxy"
    subprocess.run(flags + ["-o", str(exe), str(REPO / "tests/builtin/lapvxy.c"), str(source),
                            str(REPO / "src/win386/rdcuvkbd.c")], check=True)
    return [c for c in KEYS if subprocess.run([str(exe), c], capture_output=True, timeout=60).returncode]


K = "rdculavy.c"
ALTERED_KEYS = (
    ("a keyboard taken without being asked to", "plat_kbd_wanted(void) { return wanted; }", "plat_kbd_wanted(void) { return 1; }"),
    ("a refused press told as taken", "    return code & 0x80 || keys.down[0][before >> 3] >> (before & 7) & 1;", "    return 1;"),
    ("Ctrl+Break taken for Print Screen", "sc[1] == 0x46", "0"),
    ("a refused Pause told as taken", "return keys.queued > before || !before;", "return 1;"),
    ("the E0 keys taken for the others", "(sc[0] == 0xE0 ? 0x80 : 0)", "0"),
    ("a machine's state not looked at", "status = focus ? VM_STATUS(focus) : 0;", "status = 0;"),
    ("a key sent twice while VKD waits for one", "        has_next = 0;\n        calls[", "        calls["),
    ("a refused byte lost", "            has_next = 1;\n        }\n", "        }\n"),
    ("a held call not known", "{ return forcing; }", "{ return 0; }"),
    ("no lock lights", "    if (wanted && rdcu_vkbd_ready(", "    if (0 && rdcu_vkbd_ready("),
    ("the call of a machine that ends kept", "    forcing = left;\n", ""),
    ("another machine's end takes the call", "if (calls[i] != vm) calls", "if (0) calls"),
    ("keys left at Windows' end", "    wanted = 0;\n    lap_keys_send();", "    wanted = 0;"),
    ("a Shift left to DOS", "code == 0xAA || ", ""),
    ("the BIOS's words cleared for another keyboard", "    if (modifiers) {", "    if (1) {"),
    ("a keyboard still taken after the end", "    wanted = 0;\n    lap", "    lap"),
)


VARIANTS = (("owed=1",), ("divisor=65536",), ("divisor=65536", "mode3=1"), ("divisor=1193",), ("divisor=11932",), ("divisor=1193", "mode3=1"))


def sweep(exe, args, stride):
    jobs = []
    for s in args.only or SCENARIOS:
        out = one((exe, s))[1]
        n = int(out.split()[2]) if out.startswith("ok") else 0
        for fault in args.fault or FAULTS:
            jobs += [(exe, s, fault, at) for at in range(1, n, stride)]
    bad, worst, stood = {}, 0, {}
    with Pool(args.jobs) as pool:
        for job, out in pool.imap_unordered(one, jobs, 64):
            if out.startswith("FAIL"):
                bad.setdefault((out, job[0], job[1]), []).append(job[2])
            else:
                worst = max(worst, int(out.split()[4]))
                if int(out.split()[-1]):
                    stood.setdefault(job[:2], []).append((job[2], int(out.split()[-1])))
    for (s, fault), ats in sorted(stood.items()):
        first = min(ats)[0]
        if (s, fault) in STANDS:
            print("the known limit: %s %s, %d times, first at %d, interrupts off for up to %d us while the controller stood"
                  % (s, fault, len(ats), first, max(us for _, us in ats)))
        else:
            bad["FAIL interrupts off while the controller stood", s, fault] = [at for at, _ in ats]
    return jobs, bad, worst


H, T, D = "rdculavh.c", "rdculavt.c", "rdculavd.c"


def many(scenario, fault, first, last, step):
    return ["%s %s %d" % (scenario, fault, at) for at in range(first, last, step)]


def inside(scenario, fault, first, last, step, transactions=(1, 2, 3, 4)):
    """Counted from the ADh that begins a transaction."""
    return ["%s %s %d from=%d" % (scenario, fault, at, t) for t in transactions for at in range(first, last, step)]



# name, file, the text, what takes its place, the runs of which one must fail
ALTERED = (
    ("the pad taken inside a packet of VKD's", H, "    if (passed != gap_seen || (inb(0x64) & ST_OBF)) {", "    if (0) {", ["plain shift=%d" % n for n in range(0, 34000, 700)]),
    ("VKD's packet not filled up", H, "        while (vkd3) if (!keys_held() || !pass_one()) goto close;\n", "", ["deaf"]),
    ("no AEh of the driver's own", H, "static void keyboard_on(void)\n{\n", "static void keyboard_on(void)\n{\n    return;\n", ["plain"]),
    ("the DOS driver's debt of an AEh forgotten", H, "    pay(&ae_owed, 0xAE);\n    pay(&a7_owed", "    pay(&a7_owed", ["crash owed=1", "plain owed=1"]),
    ("no watch", H, "    watch(now);\n\n", "", ["deaf"]),
    ("the port left off after a trip", H, "        due = plat_ms() + (result == NOT_BEGUN ? LOOK_MS : AGAIN_MS);", "        shut = 1;", ["deaf"]),
    ("no end to the trips", H, "    if (trips >= 2 && now - trip2 < MINUTE_MS) shut = 1;\n", "", ["deaf"]),
    ("an IRQ 12 with no byte goes on to VKD", H, "    /* No byte of the pad, or one a step", "    if (!claimed) return 1;\n    /* No byte of the pad, or one a step", ["plain"]),
    ("the claim kept after F4h", H, "            result = DONE;\n            claimed = 0;\n", "            result = DONE;\n", ["plain"]),
    ("a button held as the pad is left", H, "    held = 0;\n    offer(0, 0, 0, 0, 0, 0, 1);\n", "", ["deaf", "lost", "dos"]),
    ("no window in the long waits", H, "    window(us >= 50);\n", "", ["plain"]),
    ("no window for a controller that stands still", H, "    if (us < 50) {\n", "    if (us < 50) {\n        return;\n", many("plain", "stuck300", 5, 1200000, 20011)),
    ("an AEh between a command and its data", H, "    window(us >= 50);\n", "    window(1);\n", many("lost", "stuck30", 5, 1200000, 2011)),
    ("windows opened on a byte of the pad", H, "    return (st & ST_PAD) == ST_PAD;\n", "    return 0;\n", inside("plain", "staleirq", 5, 30000, 97)),
    ("the reset's answer not looked at", H, "aux_read(1000) != 0xAA || aux_read(30) != 0", "aux_read(1000) == 0x55", inside("plain", "halfreset", 1, 2, 1)),
    ("a late answer to the set-up let through", H, "            if (aux_cmd(set_up[i])) goto close;", "            aux_cmd(set_up[i]);", inside("plain", "lateonce", 3, 120000, 251, (2,))),
    ("no give-back at Windows' end", H, "static void finish(void)\n{\n", "static void finish(void)\n{\n    return;\n", ["plain", "deaf", "dos"]),
    ("no A7h at a critical exit", H, "            port_off();\n            keyboard_on();\n", "            keyboard_on();\n", ["critical"]),
    ("an I2C device's button lost with a message about the pad", H, "    if (held_i2c) offer(0, 0, 0, 0, 0, 0, 0);", "    if (0) offer(0, 0, 0, 0, 0, 0, 0);", ["i2c"]),
    ("an I2C device that goes leaves its button", H, "    if (!lap_i2c_serving() && held_i2c) report_i2c(0, 0, 0, 0, 0, 0);\n", "", ["i2c"]),
    ("an I2C device's button told as the pad's", H, "p->buttons | p->pad << 8", "p->buttons | p->buttons << 8", ["i2c", "i2conly"]),
    ("no poll of the I2C devices", H, "route_vm) || i2c_works()) queue_event();", "route_vm)) queue_event();", ["i2conly"]),
    ("a key that waits forgotten when its keyboard is gone", H, " || lap_keys_wait();\n", ";\n", ["i2conly"]),
    ("the timeout reads although the event was not held back", H, " &&\n        (event || dispatching || lap_keys_held())", "", ["i2conly"]),
    ("no key while VKD waits for one or another machine has the critical section", H, "plat_ms() - served >= KEYS_MS &&", "0 &&", ["i2conly"]),
    ("a device set up in the timeout", H, "        lap_i2c_read();\n", "        lap_i2c_poll();\n", ["i2conly"]),
    ("a machine that ends not told to the keyboard's part", H, "        lap_keys_ended(vm);\n", "", ["dos"]),
    ("no poll of the I2C devices without a timeout", H, "    if (head != tail || i2c_works()) queue_event();\n    machine();", "    if (head != tail) queue_event();\n    machine();", ["i2conly"]),
    ("the I2C devices not told of the end of a suspend", H, "        lap_i2c_again();\n", "", ["i2c"]),
    ("VKD's place in its packet forgotten at a pause", H, "            if (!vkd3_known) vkd3 = 0;\n", "            vkd3 = 0;\n", ["pause"]),
    ("no look in the idle callback", H, "    machine();\n    unwatched();\n", "    unwatched();\n", ["alone"]),
    ("no word of a give-back for want of a timeout", H, "    tell(LAP_MSG_LOST);         /* or", "    /* or", ["alone"]),
    ("a report without an event left where there is no timeout", H, "    if (head != tail || i2c_works()) queue_event();\n    machine();", "    machine();", ["alone"]),
    ("a report that got no event left", H, "    if (head != tail || (route_vm", "    if ((route_vm", ["alone"]),
    ("a session that lost the mouse not looked at", H, " || (route_vm && vmd_mouse_owner() != route_vm)", "", ["alone"]),
    ("a reset of the pad not seen", H, "    if (resumed || ps2_relative_restart_due()) return 1;\n", "", ["lost"]),
    ("a mouse block inside the USB driver's header", D, "        *(const u16 *)(b + 10) < 20 || ", "        ", ["dos"]),
    ("a session's event cancelled after it has begun", D, "    dos->event = 0;                     /* begun", "    /* begun", ["dos"]),
    ("a new handler given the old one's reports", D, "            dos->count = dos->level = 0;        /* another", "            ;                                   /* another", ["dos"]),
    ("the watch given up before there is another", H, "        if (old) vmm_cancel_timeout(old);\n    } else timer = old; ", "    }\n    if (old) vmm_cancel_timeout(old); ", ["alone"]),
    ("another driver's port watched", H, "                foreign = 1;\n                usable = 0;\n", "", ["late"]),
    ("another driver's port left off", H, "                a8_owed = claimed != 0; ", "", ["lateoff"]),
    ("another driver not asked for once the watch has given up", H, "        if ((!usable && !lap_i2c_serving()) || terminating", "        if ((!usable && !lap_i2c_serving()) || shut || terminating", ["lateshut"]),
    ("no word for a button as the first take fails", H, "            held = 0;\n            offer(0, 0, 0, 0, 0, 0, 1);\n", "            ;\n", ["failed"]),
    ("another driver's port watched after a trip", H, "            if (state != LAP_OURS && state != LAP_BETWEEN && !in_step) {", "            if (state == LAP_VKD && !in_step) {", ["lateoff"]),
    ("INT 33h's block forgotten", D, "    block_at = ((u32)segment << 4) + offset + *(const u16 *)(b + 10);\n", "", ["dos"]),
    ("a DOS session's button kept", H, "    if (route_vm && route_vm != system_vm) lap_dos_post(route_vm, 0, 0, 0, 0);\n    route_vm = target;", "    route_vm = target;", ["dos"]),
    ("a wait counted by the last count alone", T, "step = count <= last ? last - count : last;", "step = last - count;", ["clock divisor=1193", "clock divisor=11932"]),
)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("winhid", "platform", "work"):
        p.add_argument("--" + name, required=True)
    p.add_argument("--stride", type=int, default=97)
    p.add_argument("--jobs", type=int, default=2)
    p.add_argument("--only", action="append")
    p.add_argument("--fault", action="append")
    p.add_argument("--no-sweep", action="store_true")
    p.add_argument("--altered", help="only altered copies with this in their name")
    args = p.parse_args()
    work = Path(args.work)
    exe = build(args, work)
    fails = 0
    for s in args.only or SCENARIOS:
        for v in VARIANTS:
            _, out = one((exe, s) + v)
            print("%-9s %-24s %s" % (s, " ".join(v), out))
            fails += out.startswith("FAIL")
    if not args.no_sweep and not fails:
        jobs, bad, worst = sweep(exe, args, args.stride)
        for (out, s, fault), ats in sorted(bad.items(), key=lambda b: -len(b[1])):
            print("%s: %s %s, %d times, first at %d" % (out, s, fault, len(ats), min(ats)))
        fails += len(bad)
        print("%d runs with a fault, %d kinds of failure; the longest time with interrupts off %d us" % (len(jobs), len(bad), worst))
    if args.altered is None:
        failed = client(args, work / "client")
        print("the I2C client: %d cases%s" % (len(CLIENT), ", FAILED: " + " ".join(failed) if failed else ", ok"))
        fails += len(failed)
        text = (VXD / I).read_text()
        for name, old, new in ALTERED_CLIENT:
            if text.count(old) != 1:
                print("altered copy: its text is found %d times: %s" % (text.count(old), name))
                fails += 1
                continue
            failed = client(args, work / "client-alt", text.replace(old, new))
            print("altered copy %s: %s (%s)" % ("rejected" if failed else "PASSED", name, " ".join(failed) or "every case"))
            fails += not failed
        failed = keyboard(work / "keys")
        print("the keyboard's part: %d cases%s" % (len(KEYS), ", FAILED: " + " ".join(failed) if failed else ", ok"))
        fails += len(failed)
        text = (VXD / K).read_text()
        for name, old, new in ALTERED_KEYS:
            if text.count(old) != 1:
                print("altered copy: its text is found %d times: %s" % (text.count(old), name))
                fails += 1
                continue
            failed = keyboard(work / "keys-alt", text.replace(old, new))
            print("altered copy %s: %s (%s)" % ("rejected" if failed else "PASSED", name, " ".join(failed) or "every case"))
            fails += not failed
    for i, (name, file, old, new, runs) in enumerate(ALTERED):
        if args.altered is not None and args.altered not in name:
            continue
        copy = work / ("alt%d" % i)
        shutil.rmtree(copy, ignore_errors=True)
        shutil.copytree(VXD, copy / "src")
        text = (copy / "src" / file).read_text()
        if text.count(old) != 1:
            print("altered copy: its text is found %d times: %s" % (text.count(old), name))
            fails += 1
            continue
        (copy / "src" / file).write_text(text.replace(old, new))
        alt = build(args, copy, copy / "src")
        # only a run that the driver itself passes says anything
        caught = ""
        with Pool(args.jobs) as pool:
            for job, out in pool.imap(one, [(alt,) + tuple(r.split()) for r in runs]):
                if out.startswith("FAIL") and one((exe,) + job)[1].startswith("ok"):
                    caught = "%s; %s" % (" ".join(map(str, job)), out)
                    break
        print("altered copy %s: %s (%s)" % ("rejected" if caught else "PASSED", name, caught or "%d runs" % len(runs)), flush=True)
        fails += not caught
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
