"""Check part 5 USB SCSI topology and QMP arguments without running a guest."""

import json
import os
import struct
import sys
import unittest
from io import StringIO
from itertools import count
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, call, mock_open, patch

import hostrun
from fncall import check_completion

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "boot"))
import bootrun


ATTACH = ("qom-set", dict(path="/machine/peripheral/devsp", property="attached", value=True))
READ_COPY = [r"C:\>COPY /B E:\S8M.BIN NUL"]
WRITE_COPY = [r"C:\>COPY C:\RDCU\F8M.BIN E:\W8M.BIN"]
DOS_BASELINE = [r"C:\>"]
FNCALL_DONE = b"FNCALL: done\r\n"


def completion_dumps(dump):
    return (dump, dump.removesuffix(FNCALL_DONE), dump + FNCALL_DONE,
            FNCALL_DONE + dump.removesuffix(FNCALL_DONE), dump + dump, dump[:-2])


def tree_dump(driver, luns, letters, port=9, hctype=4):
    controller, other, target = (bytearray(156) for _ in range(3))
    controller[0] = 1
    struct.pack_into("<H", controller, 4, 0x4000)
    controller[22] = hctype
    struct.pack_into("<I", controller, 40, 0x20)
    for node, device, root_port in ((other, 2, 5), (target, 12, port)):
        node[:4] = bytes((2, 1, 2, root_port))
        struct.pack_into("<HH", node, 4, device, 0x4000)
    # A matching storage entry on another port cannot stand in for the target.
    other[21], other[49], other[52:54] = 5, 1, b"E\0"
    target[21], target[49], target[52:52 + len(letters)] = driver, luns, letters
    data = controller + other + target
    lines = ["FN 0010 00000000 00000000 00000000 00004000: AX=0000 status=0000 retlen=%08X" % len(data)]
    data += b"\xA5" * (0x4000 + 16 - len(data))
    lines += ["  %04X: %s" % (i, data[i:i + 32].hex(" ").upper()) for i in range(0, len(data), 32)]
    return ("\r\n".join(lines) + "\r\n").encode("ascii") + FNCALL_DONE


BIOS82_SERVED = "BIOS disk 82h is slot 1 (target): its INT 13h calls are served here\n"


class QmpModel:
    def __init__(self, missing_drive=False):
        self.commands = []
        self.missing_drive = missing_drive

    def cmd(self, name, **props):
        self.commands.append((name, props))
        if self.missing_drive and props.get("driver") == "scsi-hd":
            self.missing_drive = False
            raise RuntimeError("drive unavailable")
        if name == "human-monitor-command":
            return "OK\n"


def topology(hc, speed, *, scenario="main", luns=1, model="usb-uas"):
    return hostrun.topology5(SimpleNamespace(hc=hc, scenario=scenario, uas_speed=speed,
                                             uas_model=model, uas_luns=luns))


class StorageTopology(unittest.TestCase):
    def assert_attached(self, command):
        self.assertEqual(command, ATTACH)
        self.assertIs(command[1]["value"], True)

    def storejet(self):
        s = topology("xhci", "super", model="usb-uas-storejet")["by_role"]["plug"]
        s["img"] = "stick.img"
        return s

    def test_usb2_and_usb3_ports(self):
        for hc, speed, port in (("ehci", "high", "1"), ("xhci", "high", "5"),
                                ("xhci", "super", "1"), ("uhci", "full", "1"),
                                ("ohci", "full", "1")):
            with self.subTest(hc=hc, speed=speed):
                t = topology(hc, speed)
                self.assertEqual(t["by_role"]["plug"]["qdev"],
                                 "usb-uas,id=devsp,bus=hc0.0,port=" + port)
                self.assertEqual(t["at_boot"], [t["by_role"]["bios"]["qdev"]])
                self.assertNotEqual(t["by_role"]["bios"]["port"], port)

    def test_rejects_unavailable_port_speed(self):
        with self.assertRaises(SystemExit):
            topology("uhci", "high")

    def test_original_bot_topology(self):
        t = topology("ehci", None)
        self.assertEqual(t["by_role"]["plug"]["qdev"], "usb-storage,id=devsp,drive=sp,bus=hc0.0,port=2")
        self.assertNotIn("scsi", t["by_role"]["plug"])

    def test_add_bridge_then_luns(self):
        s = topology("xhci", "high", scenario="unplug", luns=2,
                     model="usb-uas-dual")["by_role"]["plug"]
        q = QmpModel()
        hostrun.Run.add_scsi_stick(SimpleNamespace(q=q), s)
        self.assertEqual([name for name, _ in q.commands], ["device_add"] * 3 + ["qom-set"])
        self.assert_attached(q.commands[-1])
        bridge, first, second = [props for _, props in q.commands[:-1]]
        self.assertEqual(bridge, dict(driver="usb-uas-dual", id="devsp", bus="hc0.0", port="5"))
        for lun, child in enumerate((first, second)):
            self.assertEqual(child, dict(driver="scsi-hd", id="devsp-lun%d" % lun,
                                         bus="devsp.0", channel=0, **{"scsi-id": 0}, lun=lun,
                                         drive=("sp1" if lun else "sp")))

    def test_unplug_qemu_command_and_replug(self):
        for luns in (1, 2):
            with self.subTest(luns=luns):
                self.check_unplug_qemu_command_and_replug(luns)

    def check_unplug_qemu_command_and_replug(self, luns):
        run = hostrun.Run.__new__(hostrun.Run)
        run.a = SimpleNamespace(qemu="qemu", cpu="pentium", part=5, port=4810,
                                scenario="unplug", smm="auto")
        run.disk = "dos.img"
        run.dir = "."
        run.e9 = "e9.log"
        run.result = {}
        run.topo = topology("xhci", "high", scenario="unplug", luns=luns)
        target = run.topo["by_role"]["plug"]
        target.update(img="stick sp,raw.img", lun1_img="sp1.img")
        self.assertEqual(target["uas_bps"], 131072)
        self.assertEqual(target["uas_bps_write"], 32768)
        target["uas_bps"] = 65536
        with patch.object(hostrun, "open", mock_open(), create=True), \
             patch.object(hostrun.subprocess, "Popen") as popen, patch.object(hostrun, "Qmp"):
            run.start()
        cmd = popen.call_args.args[0]
        self.assertIn("throttle-group,id=uas-unplug,x-bps-read=65536,x-bps-write=32768"
                      ",x-bps-read-max=0,x-bps-write-max=0", cmd)
        self.assertFalse(any("iops" in arg for arg in cmd))
        file, raw, rate, split = [cmd[i + 1] for i, arg in enumerate(cmd) if arg == "-blockdev"]
        self.assertEqual(json.loads(file), {"driver": "file", "node-name": "sp-file", "filename": target["img"],
                                           "cache": {"direct": True}})
        self.assertEqual(raw, "driver=raw,node-name=sp-raw,file=sp-file")
        self.assertEqual(rate, "driver=throttle,node-name=sp-rate,throttle-group=uas-unplug,file=sp-raw")
        self.assertEqual(split, "driver=blkdebug,node-name=sp,image=sp-rate,max-transfer=4096")
        self.assertEqual("if=none,id=sp1,format=raw,file=sp1.img" in cmd, luns == 2)
        self.assertFalse(any(arg.startswith("if=none,id=sp,") for arg in cmd))

        run.q = QmpModel()
        for _ in range(3):
            run.add_scsi_stick(target)
        stride = luns + 2
        self.assertEqual([name for name, _ in run.q.commands], (["device_add"] * (luns + 1) + ["qom-set"]) * 3)
        self.assertEqual([props["port"] for _, props in run.q.commands[::stride]], ["5"] * 3)
        self.assertEqual([props["drive"] for _, props in run.q.commands[1::stride]], ["sp"] * 3)
        if luns == 2:
            self.assertEqual([props["drive"] for _, props in run.q.commands[2::stride]], ["sp1"] * 3)
        run.q = QmpModel(missing_drive=True)
        with self.assertRaisesRegex(RuntimeError, "drive unavailable"):
            run.add_scsi_stick(target)
        self.assertNotIn("human-monitor-command", [name for name, _ in run.q.commands])

    def test_unplug_bot_keeps_raw_drive(self):
        for speed, model in ((None, "usb-uas"), ("high", "usb-uas-storejet"),
                             ("super", "usb-uas-storejet")):
            with self.subTest(speed=speed, model=model):
                target = topology("xhci", speed, scenario="unplug", model=model)["by_role"]["plug"]
                target["img"] = "sp.img"
                self.assertEqual(hostrun.stick_drive_args(target), ["-drive", "if=none,id=sp,format=raw,file=sp.img"])

    def test_boot_bridge_and_disk(self):
        for hc, port in (("ehci", "1"), ("xhci", "5")):
            with self.subTest(hc=hc):
                controller, devices = bootrun.boot_storage(SimpleNamespace(hc=hc, uas_model="usb-uas"))
                self.assertIn("id=hc0", controller)
                self.assertEqual(devices[0], dict(driver="usb-uas", id="st0", bus="hc0.0", port=port))
                self.assertEqual(devices[1]["bus"], "st0.0")
                self.assertEqual(devices[1]["drive"], "stick")
                self.assertEqual(bootrun.device_options(devices)[1],
                                 "usb-uas,id=st0,bus=hc0.0,port=" + port)
                self.assertTrue(bootrun.device_options(devices)[3].startswith("scsi-hd,"))
        _, native = bootrun.boot_storage(SimpleNamespace(hc="uhci", uas_model=None))
        self.assertEqual(bootrun.device_options(native),
                         ["-device", "usb-storage,id=st0,drive=stick,bus=hc0.0"])

    def test_missing_drive_recreated_on_replug(self):
        s = topology("ehci", "high")["by_role"]["plug"]
        s["img"] = "stick.img"
        run = object.__new__(hostrun.Run)
        run.q = QmpModel(missing_drive=True)
        run.add_scsi_stick(s)
        self.assertEqual([name for name, _ in run.q.commands],
                         ["device_add", "device_add", "human-monitor-command", "device_add", "qom-set"])
        self.assertEqual(run.q.commands[1], run.q.commands[3])
        self.assert_attached(run.q.commands[-1])

    def test_storejet_adds_own_lun_then_attaches(self):
        s = self.storejet()
        self.assertIn("drive=sp", s["qdev"].split(","))
        run = object.__new__(hostrun.Run)
        run.q = QmpModel()
        run.add_scsi_stick(s)
        self.assertEqual(run.q.commands[:-1], [
            ("device_add", dict(driver="usb-uas-storejet", id="devsp", bus="hc0.0", port="1", drive="sp"))
        ])
        self.assert_attached(run.q.commands[-1])

    def test_storejet_rejects_two_luns(self):
        with self.assertRaisesRegex(SystemExit, r"requires --uas-luns 1"):
            topology("xhci", "super", model="usb-uas-storejet", luns=2)

    def test_storejet_restores_missing_drive_and_retries_once(self):
        for response in ("OK\n", ""):
            with self.subTest(response=response):
                run = object.__new__(hostrun.Run)
                run.q = Mock()
                run.q.cmd.side_effect = [RuntimeError("drive unavailable"), [{"device": "other"}],
                                         response, {}, {}]
                run.add_scsi_stick(self.storejet())
                bridge = call("device_add", driver="usb-uas-storejet", id="devsp",
                              bus="hc0.0", port="1", drive="sp")
                self.assertEqual(run.q.cmd.call_args_list[:-1], [
                    bridge, call("query-block"),
                    call("human-monitor-command", **{
                        "command-line": "drive_add 0 if=none,id=sp,format=raw,file=stick.img"}),
                    bridge,
                ])
                args, props = run.q.cmd.call_args
                self.assertEqual(args, ("qom-set",))
                self.assert_attached((args[0], props))

    def test_storejet_reraises_add_error_when_drive_exists(self):
        run = object.__new__(hostrun.Run)
        run.q = Mock()
        error = RuntimeError("port is occupied")
        run.q.cmd.side_effect = [error, [{"device": "sp"}], "OK", {}, {}]
        with self.assertRaises(RuntimeError) as caught:
            run.add_scsi_stick(self.storejet())
        self.assertIs(caught.exception, error)
        self.assertEqual([args[0] for args, _ in run.q.cmd.call_args_list], ["device_add", "query-block"])

    def test_storejet_surfaces_drive_restore_failure(self):
        run = object.__new__(hostrun.Run)
        run.q = Mock()
        run.q.cmd.side_effect = [RuntimeError("drive unavailable"), [], "Could not open stick.img\r\n", {}, {}]
        with self.assertRaisesRegex(RuntimeError, r"Could not open stick\.img"):
            run.add_scsi_stick(self.storejet())
        self.assertEqual([args[0] for args, _ in run.q.cmd.call_args_list],
                         ["device_add", "query-block", "human-monitor-command"])

    def test_failed_attach_deletes_bridge(self):
        s = topology("ehci", "high")["by_role"]["plug"]
        run = object.__new__(hostrun.Run)
        run.q = Mock()
        error = RuntimeError("attach failed")
        run.q.cmd.side_effect = [{}, {}, error, {}]
        with self.assertRaises(RuntimeError) as caught:
            run.add_scsi_stick(s)
        self.assertIs(caught.exception, error)
        self.assertEqual([args[0] for args, _ in run.q.cmd.call_args_list],
                         ["device_add", "device_add", "qom-set", "device_del"])
        self.assertEqual(run.q.cmd.call_args, call("device_del", id="devsp"))


class UasCli(unittest.TestCase):
    def test_model_speed_checks(self):
        argv = ["hostrun.py", "--base", "base.img", "--system", "msdos622", "--mem", "raw",
                "--driver", ".", "--run", "run", "--part", "5"]
        for hc, speed, model, refused, message in (
            ("uhci", "full", "usb-uas", False, "no full-speed descriptors"),
            ("ohci", "full", "usb-uas", False, "no full-speed descriptors"),
            ("xhci", "super", "usb-uas", False, ""),
            ("xhci", "super", "usb-uas-storejet", True, "offers Bulk-Only"),
            ("ehci", "high", "usb-uas", False, ""),
            ("xhci", "super", "usb-uas", True, ""),
            ("uhci", "full", "usb-uas-storejet", False, ""),
            ("xhci", "super", "usb-uas-storejet", False, ""),
            ("uhci", "full", "usb-uas-custom", False, ""),
            ("xhci", "super", "usb-uas-custom", False, ""),
            ("xhci", "super", "usb-uas-custom", True, ""),
        ):
            with self.subTest(hc=hc, speed=speed, model=model, refused=refused):
                args = argv + ["--hc", hc, "--uas-speed", speed, "--uas-model", model]
                if refused:
                    args.append("--uas-refused")
                with patch.object(sys, "argv", args), patch.object(sys, "stderr", StringIO()) as stderr, \
                     patch.object(hostrun, "Run") as run, patch.object(sys, "stdout", StringIO()):
                    run.return_value.result = {"checks": {}}
                    if message:
                        with self.assertRaises(SystemExit) as caught:
                            hostrun.main()
                        self.assertEqual(caught.exception.code, 2)
                        self.assertIn(message, stderr.getvalue())
                        run.assert_not_called()
                    else:
                        self.assertEqual(hostrun.main(), 0)
                        run.return_value.go.assert_called_once_with()


class LunEvidence(unittest.TestCase):
    def fixture(self, log, write_fails=False, run_type=hostrun.Run):
        run = object.__new__(run_type)
        run.topo = topology("xhci", "high", luns=2)
        run.a = SimpleNamespace()
        run.result = {"checks": {}, "screens": {}}
        run.log_e9 = lambda: log
        run.commands = []
        run.written = set()

        def cmd(text, expect, label, timeout=60, **kwargs):
            run.commands.append(text)
            if text.startswith("DIR"):
                # Letter order differs from slot order and LUN order.
                run.result["screens"][label] = ["LUN1     TXT" if "E:" in text else "PLUG     TXT"]
            return not (write_fails and "F:\\UASWR.TXT" in text)

        run.cmd5 = cmd
        return run

    def test_luns_require_distinct_slots_disks_and_letters(self):
        first = "dos: blk: slot 3: a disk, LUN1\ndos: blk: disk1 part 0 -> E:\n"
        for added in ("", "dos: blk: disk2 part 0 -> F:\n",
                      "dos: blk: slot 5: a disk, LUN0\ndos: blk: disk1 part 0 -> F:\n",
                      "dos: blk: slot 5: a disk, LUN0\ndos: blk: disk2 part 0 -> E:\n"):
            with self.subTest(added=added):
                run = self.fixture(first + added)
                self.assertIsNone(run.uas_lun_io(0))
                self.assertFalse(run.result["checks"]["two UAS LUNs have separate slots and letters"])

    def test_initial_boot_luns(self):
        from importlib import import_module

        at_start = import_module("s3-at-start")
        slots = "dos: blk: slot 3: a disk, LUN1\ndos: blk: slot 5: a disk, LUN0\n"
        one = "dos: blk: disk1 part 0 -> E:\n"
        two = "dos: blk: disk2 part 0 -> F:\n"
        for name, initial, late, wrong, expected in (
                ("batched", slots + one + two, "", False, True),
                ("reversed publication", slots + two + one, "", False, True),
                ("missing publication", slots + one, "", False, False),
                ("duplicate disk", slots + one + two.replace("disk2", "disk1"), "", False, False),
                ("duplicate letter", slots + one + two.replace("F:", "E:"), "", False, False),
                ("wrong markers", slots + one + two, "", True, False),
                ("late second LUN", slots.splitlines(keepends=True)[0] + one,
                 slots.splitlines(keepends=True)[1] + two, False, False)):
            with self.subTest(name=name):
                run = self.fixture(initial, run_type=at_start.AtStart)
                run.uas_probe = Mock()
                run.log_e9 = Mock(side_effect=[initial, initial + late])
                if wrong:
                    def wrong_marker(text, expect, label, **kwargs):
                        run.result["screens"][label] = ["PLUG     TXT"]
                        return True
                    run.cmd5 = wrong_marker
                run.sc_main()
                self.assertEqual(run.result["checks"]["both LUNs published at initial boot"], expected)
                evidence = run.result["uas_luns"]
                if expected:
                    self.assertEqual([(entry["lun"], entry["slot"], entry["disk"], entry["letter"])
                                      for entry in evidence], [(0, 5, 2, "F"), (1, 3, 1, "E")])
                else:
                    self.assertEqual(evidence, [])

    def test_initial_target_attaches_before_cpu_start(self):
        from importlib import import_module

        run = self.fixture("", run_type=import_module("s3-at-start").AtStart)
        events = Mock()
        run.q = events.qmp
        run.add_scsi_stick = events.attach
        command = ["qemu"]

        def start():
            hostrun.smm_rule(command, "on")
            events.start(command.copy())

        with patch.object(hostrun.Run, "start", side_effect=start):
            run.start()
        self.assertEqual(events.mock_calls, [
            call.start(["qemu", "-S"]), call.attach(run.topo["by_role"]["plug"]), call.qmp.cmd("cont"),
        ])
        self.assertTrue(run.result["target_attached_before_cpu_start"])

    def test_main_cannot_pass_with_only_the_first_lun(self):
        run = self.fixture("dos: blk: slot 3: a disk, LUN0\ndos: blk: disk1 part 0 -> F:\n")
        run.plug = lambda role: ["F"]
        run.copies = Mock()
        run.q = Mock()
        run.wait_screen = Mock(return_value=([], True))
        log = run.log_e9()
        run.log_e9 = Mock(side_effect=["", "", log, log, log])
        with patch.object(hostrun.time, "sleep"):
            run.sc_main()
        self.assertFalse(run.result["checks"]["the plugged stick got a letter"])
        self.assertFalse(run.result["checks"]["two UAS LUNs have separate slots and letters"])
        run.copies.assert_called_once_with("D", "bios")

    def test_successful_io_over_wrong_transport_fails_verdict(self):
        log = (
            "dos: storage: descriptor c0330/9/0 if 0 alt 0 subclass 06 protocol 50 endpoints 2\n"
            "dos: storage: descriptor c0330/9/0 if 0 alt 1 subclass 06 protocol 62 endpoints 4\n"
            "dos: storage: probe c0330/9/0 device 1234:5678 speed 2 descriptors 2 bound 0/0/50\n"
            "dos: storage: descriptor c0330/5/0 if 0 alt 1 subclass 06 protocol 62 endpoints 4\n"
            "dos: storage: probe c0330/5/0 device 1234:5678 speed 2 descriptors 1 bound 0/1/62\n"
        )
        for evidence, want in (
            (log, False),
            (log.replace("9/0 device 1234:5678 speed 2 descriptors 2 bound 0/0/50",
                         "9/0 device 1234:5678 speed 2 descriptors 2 bound 0/1/62"), True),
            (log.replace("speed 2 descriptors 2 bound 0/0/50", "speed 3 descriptors 2 bound 0/1/62"), False),
            (log.replace("speed 2 descriptors 2 bound 0/0/50", "speed 2 descriptors 2 bound 0/2/62"), False),
        ):
            with self.subTest(evidence=evidence):
                restart = BIOS82_SERVED + log.replace("bound 0/0/50", "bound 0/1/62")
                run = self.restart_fixture("high", restart, "E", model="usb-uas-dual", attach_log=evidence)
                run.copies.assert_any_call("E", "plug")
                self.assertTrue(run.result["checks"]["the plugged stick got a letter"])
                self.assertEqual(all(run.result["checks"].values()), want)

    def restart_fixture(self, speed, restart_log, marker_letter, model="usb-uas", attach_log=None,
                        safe_cycle=False, omit=None):
        bot = "dos: storage: descriptor c0330/9/0 if 0 alt 0 subclass 06 protocol 50 endpoints 2\n"
        uas = "dos: storage: descriptor c0330/9/0 if 0 alt 1 subclass 06 protocol 62 endpoints 4\n"
        dual = model == "usb-uas-dual"
        good_probe = ((bot if dual else "") + uas +
                      "dos: storage: probe c0330/9/0 device 1234:5678 speed 2 descriptors %d bound 0/1/62\n"
                      % (2 if dual else 1))
        run = self.fixture("")
        run.a = SimpleNamespace(uas_speed=speed, hc="xhci", scenario="main")
        run.topo = topology("xhci", speed, model=model)
        run.plug = Mock(return_value=["E"])
        run.copies = Mock()
        run.q = Mock()
        run.wait_screen = Mock(return_value=([], True))
        bios = "BIOS disk 81h is slot 0\n"
        initial = good_probe if attach_log is None else attach_log
        volumes = ("dos: blk: slot 3: a disk, LUN0\ndos: blk: disk1 part 0 -> E:\n"
                   if safe_cycle else "")
        if not safe_cycle:
            run.uas_safe_cycle = Mock(return_value=True)
        replugged = volumes.replace("slot 3", "slot 4").replace("disk1", "disk2")
        ejected = []
        run.log_e9 = lambda: (bios + (initial + volumes if run.plug.called else "") +
                              "".join(ejected) +
                              (good_probe + replugged if run.plug.call_count == 2 and omit != "bind" else "") +
                              (hostrun.BANNER4 + "\n" + bios + restart_log if run.q.keys.called else ""))

        def cmd(text, expect, label, timeout=60, **kwargs):
            run.commands.append(text)
            if text == "DIR %s:" % marker_letter and run.q.keys.called:
                run.result["screens"][label] = ["PLUG     TXT", "W8M      BIN"]
            if text.startswith("C:\\RDCU\\FNCALL 41") and omit != "flush":
                run.result["screens"][label] = [
                    "FN 0041 00000000 00000000 00000000 00000000: AX=0000 status=0000 retlen=00000002"
                ]
            if text.startswith("C:\\RDCU\\RDCUTRDO /E") and omit != "eject":
                run.result["screens"][label] = ["Device 12 can be removed safely."]
                ejected.append("dos: device 11: slot %d flushed its cache\n" % (4 if omit == "wrong eject" else 3))
                ejected.append("dos: device 11: slot %d stopped\n" % (4 if omit == "wrong stop" else 3))
                ejected.append("dos: blk: slot 3: the disk is gone\n")
            ok = (omit != "read" or label != "safe replug: read 64K")
            run.result["checks"][label] = ok
            return ok

        run.cmd5 = cmd
        with patch.object(hostrun.time, "sleep"):
            run.sc_main()
        return run

    def test_main_requires_successful_flush_eject_and_fresh_replug(self):
        restart = (
            BIOS82_SERVED +
            "dos: storage: descriptor c0330/9/0 if 0 alt 1 subclass 06 protocol 62 endpoints 4\n"
            "dos: storage: probe c0330/9/0 device 1234:5678 speed 2 descriptors 1 bound 0/1/62\n"
        )
        for omit in (None, "flush", "eject", "wrong eject", "wrong stop", "bind", "read"):
            with self.subTest(omit=omit):
                run = self.restart_fixture("high", restart, "E", safe_cycle=True, omit=omit)
                checks = run.result["checks"]
                self.assertEqual(all(checks.values()), omit is None)
                if omit in ("flush", "eject", "wrong eject", "wrong stop"):
                    run.q.cmd.assert_not_called()
                else:
                    run.q.cmd.assert_called_once_with("device_del", id="devsp")
                    self.assertEqual(run.plug.call_count, 2)
                    if omit != "bind":
                        self.assertEqual(run.result["uas_raw_disks"], {"RAWPLUG.TXT": 1, "RAWBACK.TXT": 2})
                    self.assertIn(r"C:\RDCU\RDCUTRDO /E E:", run.commands)

    def test_main_requires_target_tree_before_eject_and_after_replug(self):
        restart = (
            BIOS82_SERVED +
            "dos: storage: descriptor c0330/9/0 if 0 alt 1 subclass 06 protocol 62 endpoints 4\n"
            "dos: storage: probe c0330/9/0 device 1234:5678 speed 2 descriptors 1 bound 0/1/62\n"
        )
        good = tree_dump(5, 1, b"E")
        for name in ("TREEPLUG.TXT", "TREEBACK.TXT"):
            for dump in (*completion_dumps(good), good.replace(b"  0020:", b"  0000:", 1),
                         good.replace(b"  0020: ", b"  0020: FF ", 1), tree_dump(4, 1, b"E"), tree_dump(5, 2, b"E"),
                         tree_dump(5, 1, b"D"), tree_dump(5, 1, b"E", port=8),
                         tree_dump(5, 1, b"E", hctype=3), None):
                with self.subTest(name=name, correct=dump == good):
                    run = self.restart_fixture("high", restart, "E", safe_cycle=True)
                    self.assertTrue(all(run.result["checks"].values()))
                    run.a.part = 5
                    run.disk = "dos.img"
                    run.host_compare = Mock()
                    run.uas_raw_compare = Mock()
                    with patch.object(hostrun, "get_file",
                                      side_effect=lambda _, path: dump if path.endswith(name) else good):
                        run.after_quit()
                    self.assertEqual(all(run.result["checks"].values()), dump == good)
                    if dump == good:
                        first = r"C:\RDCU\FNCALL 10 0 0 0 4000 > C:\RDCU\TREEPLUG.TXT"
                        second = r"C:\RDCU\FNCALL 10 0 0 0 4000 > C:\RDCU\TREEBACK.TXT"
                        self.assertIn(first, run.commands)
                        self.assertIn(second, run.commands)
                        plug = run.commands.index(first)
                        eject = run.commands.index(r"C:\RDCU\RDCUTRDO /E E:")
                        replug = run.commands.index(second)
                        self.assertLess(plug, eject)
                        self.assertLess(eject, replug)

    def test_tree_uses_each_attachments_letters_and_expected_storage_driver(self):
        for speed, driver, count, port, before, after in (
            ("super", 5, 1, 1, b"E", b"F"),
            ("high", 5, 2, 9, b"EF", b"GH"),
        ):
            with self.subTest(speed=speed):
                run = self.fixture("")
                run.a = SimpleNamespace(uas_speed=speed, hc="xhci")
                run.topo = topology("xhci", speed, luns=count)
                run.disk = "dos.img"
                run.uas_tree_capture("TREEPLUG.TXT", before.decode("ascii"))
                run.uas_tree_capture("TREEBACK.TXT", after.decode("ascii"))
                first = tree_dump(driver, count, before, port=port)
                fresh = tree_dump(driver, count, after, port=port)
                bad_tail = fresh.replace(b"  4000: A5", b"  4000: FF", 1)
                unwritten = fresh.replace(b"retlen=000001D4", b"retlen=00000270", 1)
                for replug, want in ((fresh, True), (first, False), (bad_tail, False), (unwritten, False)):
                    with patch.object(hostrun, "get_file", side_effect=(first, replug)):
                        run.uas_tree_compare()
                    self.assertEqual(all(run.result["checks"].values()), want)

    def test_main_requires_both_target_raw_reads_and_all_sector_bytes(self):
        cases = [(None, i, name) for i in range(6) for name in hostrun.UAS_RAW_FILES]
        cases += [(omit, 0, "RAWBACK.TXT") for omit in ("RAWPLUG.TXT", "RAWBACK.TXT", "wrong disk",
                                                        "short", "bad byte", "bad status")]
        for omit, completion, capture in cases:
            with self.subTest(omit=omit, completion=completion, capture=capture):
                run = self.fixture("")
                run.a = SimpleNamespace(part=5, scenario="main", uas_speed="high")
                run.disk = "dos.img"
                run.host_compare = Mock()
                run.uas_tree_compare = Mock()
                run.result["uas_raw_disks"] = {"RAWPLUG.TXT": 1, "RAWBACK.TXT": 2}
                expected = bytes((i % 251 for i in range(512)))

                def dump(image, path):
                    if path.endswith(omit or "-"):
                        return None
                    disk = 1 if path.endswith("RAWPLUG.TXT") else 2
                    if omit == "wrong disk":
                        disk = 0
                    data = expected[:-1] if omit == "short" else expected
                    if omit == "bad byte":
                        data = expected[:-1] + bytes([expected[-1] ^ 1])
                    lines = ["FN 0021 %08X 00000001 00000001 00000200: AX=0000 status=0000 retlen=00000200" % disk]
                    if omit == "bad status":
                        lines[0] = lines[0].replace("status=0000", "status=0007")
                    data += b"\xA5" * 16
                    for i in range(0, len(data), 32):
                        lines.append("  %04X: %s" % (i, data[i:i + 32].hex(" ").upper()))
                    output = ("\r\n".join(lines) + "\r\n").encode("ascii") + FNCALL_DONE
                    if path.endswith(capture):
                        return completion_dumps(output)[completion]
                    return output

                with patch.object(hostrun, "get_file", side_effect=dump), \
                     patch.object(hostrun, "UAS_RAW_SECTOR", expected, create=True):
                    run.after_quit()
                self.assertEqual(all(run.result["checks"].values()), omit is None and completion == 0)
                if omit is None:
                    self.assertEqual(len(run.result["checks"]), 2)

    def test_uas_restart_uses_marker_without_a_bios_mapping(self):
        log = (
            "dos: blk: disk1 part 0 -> E:\n"
            "dos: blk: disk2 part 0 -> F:\n"
            "dos: storage: descriptor c0330/9/0 if 0 alt 1 subclass 06 protocol 62 endpoints 4\n"
            "dos: storage: probe c0330/9/0 device 1234:5678 speed 2 descriptors 1 bound 0/1/62\n"
        )
        run = self.restart_fixture("high", log, "F")
        self.assertTrue(all(run.result["checks"].values()))
        self.assertIn("restart", run.result["uas_probes"])
        self.assertEqual(run.result["restart_plug_letter"], "F")
        self.assertIn(r"COPY F:\S64K.BIN C:\RDCU\T64K.BIN", run.commands)

    def test_restart_rejects_wrong_or_missing_transport_evidence(self):
        descriptors = (
            "dos: storage: descriptor c0330/9/0 if 0 alt 0 subclass 06 protocol 50 endpoints 2\n"
            "dos: storage: descriptor c0330/9/0 if 0 alt 1 subclass 06 protocol 62 endpoints 4\n"
        )
        for selection in ("2 descriptors 2 bound 0/0/50", "3 descriptors 2 bound 0/1/62",
                          "2 descriptors 2 bound 0/2/62", None):
            with self.subTest(selection=selection):
                probe = ("dos: storage: probe c0330/9/0 device 1234:5678 speed " + selection + "\n"
                         if selection else "")
                run = self.restart_fixture("high", BIOS82_SERVED + descriptors + probe, "E", model="usb-uas-dual")
                self.assertFalse(all(run.result["checks"].values()))
                self.assertTrue(run.result["checks"]["after the restart: plugged stick identified by its marker"])

    def test_bot_restart_still_requires_the_bios_mapping(self):
        for log, want in (("", False), ("BIOS disk 82h is slot 1 (target): taken out of the numbers\n", False),
                          (BIOS82_SERVED, True)):
            with self.subTest(log=log):
                run = self.restart_fixture(None, "dos: blk: disk1 part 0 -> E:\n" + log, "E")
                self.assertEqual(run.result["checks"]["after the restart: 82h served"], want)

    def test_bot_matrix_requires_a_dual_alternate_at_the_target_speed(self):
        desc = "dos: storage: descriptor %s/1/0 if 0 alt %d subclass 06 protocol %s endpoints %d\n"
        for hc, speed, controller, number, reason in (
            ("uhci", "full", "c0300", 1, ""),
            ("ohci", "full", "c0310", 1, ""),
        ):
            probe = ("dos: storage: probe %s/1/0 device 1234:5678 speed %d "
                     "descriptors 2 bound 0/2/50%s\n" % (controller, number, reason))
            uas = desc % (controller, 0, "62", 4)
            bot = desc % (controller, 2, "50", 2)
            for log, want in ((uas + bot + probe, True),
                              (bot + probe.replace("descriptors 2", "descriptors 1"), False),
                              (uas + bot + probe.replace("0/2/50", "0/0/50"), False)):
                with self.subTest(hc=hc, log=log):
                    run = self.fixture(log.replace("\n", "\r\n"))
                    run.a = SimpleNamespace(uas_speed=speed, hc=hc)
                    run.topo = topology(hc, speed)
                    run.uas_probe(0, "plug")
                    self.assertEqual(all(run.result["checks"].values()), want)

    def test_superspeed_expects_uas_bound_on_the_advertised_alternate(self):
        desc = "dos: storage: descriptor c0330/1/0 if 0 alt %d subclass 06 protocol %s endpoints %d\n"
        probe = "dos: storage: probe c0330/1/0 device 1234:5678 speed 3 descriptors 2 bound %s\n"
        rows = desc % (0, "50", 2) + desc % (1, "62", 4)
        for bound, want in (("0/1/62", True), ("0/0/50", False), ("0/0/62", False)):
            with self.subTest(bound=bound):
                run = self.fixture((rows + probe % bound).replace("\n", "\r\n"))
                run.a = SimpleNamespace(uas_speed="super", hc="xhci")
                run.topo = topology("xhci", "super")
                run.uas_probe(0, "plug")
                self.assertEqual(all(run.result["checks"].values()), want)

    def test_superspeed_refusal_requires_uas_only_and_completed_probe(self):
        reason = "dos: storage: SuperSpeed UAS streams unavailable\n"
        descriptor = "dos: storage: descriptor c0330/1/0 if 0 alt %d subclass 06 protocol %s endpoints %d\n"
        uas = descriptor % (1, "62", 4)
        bot = descriptor % (0, "50", 2)
        probe = "dos: storage: probe c0330/1/0 device 1234:5678 speed 3 descriptors "
        for log, want in ((reason + uas + probe + "1 unbound (SuperSpeed UAS streams unavailable)\n", True),
                          (reason + uas, False),
                          (reason + uas + probe + "2 unbound (SuperSpeed UAS streams unavailable)\n", False),
                          (reason + uas + bot + probe + "2 unbound (SuperSpeed UAS streams unavailable)\n", False),
                          (reason + uas + probe + "1 bound 0/0/50 (SuperSpeed UAS streams unavailable)\n", False)):
            with self.subTest(log=log):
                run = self.fixture("")
                run.a = SimpleNamespace(uas_speed="super", hc="xhci")
                run.topo = topology("xhci", "super")
                run.add_scsi_stick = Mock()
                run.log_e9 = lambda: log if run.add_scsi_stick.called else ""
                with patch.object(hostrun.time, "monotonic", side_effect=(0, 41)), \
                     patch.object(hostrun.time, "sleep"):
                    run.sc_uas_refused()
                self.assertEqual(all(run.result["checks"].values()), want)

    def test_unplug_copies_use_lun_zero_in_reversed_slot_and_letter_order(self):
        first = "dos: blk: slot 3: a disk, LUN1\ndos: blk: disk1 part 0 -> F:\n"
        second = "dos: blk: slot 5: a disk, LUN0\ndos: blk: disk2 part 0 -> E:\n"
        run = self.fixture("")
        run.a = SimpleNamespace(unplug_after=0)
        run.q = Mock()
        run.dir = "."
        logs = []

        def plug(role):
            logs.append(first + second)
            return ["F", "E"]

        def directory(text, expect, label, timeout=60, **kwargs):
            if text == "DIR F:":
                run.result["screens"][label] = ["LUN1     TXT"]
            elif text == "DIR E:":
                run.result["screens"][label] = ["PLUG     TXT"]
            return True

        run.plug = plug
        run.log_e9 = lambda: "".join(logs)
        run.cmd5 = directory
        run.shot = Mock()
        run.unplug_trace = Mock(return_value="")
        run.unplug_pending_io = Mock(return_value=True)
        events = Mock()
        events.attach_mock(run.q.keys, "keys")
        events.attach_mock(run.unplug_pending_io, "trigger")

        def capture(q, path):
            if path.endswith("-before.vga"):
                events.baseline(path)
            return DOS_BASELINE

        with patch.object(hostrun.time, "sleep"), \
             patch.object(hostrun.time, "time", side_effect=range(0, 1000, 3)), \
             patch.object(hostrun, "screen_text", side_effect=capture), \
             patch.object(hostrun, "type_text") as typed:
            run.sc_unplug()
        commands = [args[1] for args, _ in typed.call_args_list if args[1].startswith("COPY")]
        self.assertEqual(commands, ["COPY /B E:\\S8M.BIN NUL", "COPY C:\\RDCU\\F8M.BIN E:\\W8M.BIN"])
        expected = []
        for direction in ("read", "write"):
            expected += [call.baseline(os.path.join(run.dir, "unplug-%s-before.vga" % direction)),
                         call.keys("ret"),
                         call.trigger(run.topo["by_role"]["plug"], direction, 0, DOS_BASELINE)]
        self.assertEqual(events.mock_calls, expected)

    def test_unplug_failure_prints_cause_and_command(self):
        run = self.fixture("")
        target = run.topo["by_role"]["plug"]
        run.a.uas_speed = "high"
        run.dir = "."
        target["copy_ranges"] = dict(read=[(256, 300)])
        command = "usb_uas_command dev 2, tag 0x1, lun 0, lun64 0x00000000-0x00000000\n"
        cdb = "scsi_disk_new_request Command: lun=0 tag=0x1 data=28 00 00 00 01 00 00 00 02 00\n"
        ready = "usb_uas_read_ready dev 2, tag 0x1\n"
        noise = "".join("trace row %02d\n" % i for i in range(1, 32))
        unmatched = command + cdb.replace("lun=0", "lun=1") + ready + noise
        pending = command + cdb + ready
        deletion = 'qmp_enter_device_del {"id":"%s"}\n' % target["id"]
        detach = "usb_port_detach bus 0, port %s\n" % target["port"]
        done = "usb_uas_scsi_complete dev 2, tag 0x1, status 0x0, residue 0\n"
        cases = [
            ("COPY ended before any matching request", "", None, ["1 file(s) copied", "C:\\>"]),
            ("no matching request in the trace", unmatched, None, []),
            ("matching request sampled but completed before detach", pending, deletion + done + detach, READ_COPY),
            ("deletion issued without proof", pending, deletion, READ_COPY),
        ]
        for cause, initial, after_delete, screen in cases:
            with self.subTest(cause=cause):
                run.q = Mock()
                run.unplug_trace = lambda: initial + (after_delete if call("device_del", id=target["id"]) in run.q.cmd.call_args_list else "")
                stdout = StringIO()
                cmd = "".join("qemu arg %02d\n" % i for i in range(1, 42))
                with patch.object(hostrun.time, "monotonic", side_effect=count(step=3)), \
                     patch.object(hostrun.time, "sleep"), \
                     patch.object(hostrun, "screen_text", return_value=screen), \
                     patch.object(hostrun, "open", mock_open(read_data=cmd), create=True), \
                     patch("sys.stdout", stdout):
                    self.assertFalse(run.unplug_pending_io(target, "read", 0, DOS_BASELINE))
                output = stdout.getvalue()
                self.assertIn("read: " + cause, output)
                self.assertIn("First 40 lines of qemu.cmd.txt:", output)
                self.assertIn("qemu arg 01\n", output)
                self.assertIn("qemu arg 40\n", output)
                self.assertNotIn("qemu arg 41\n", output)
                if after_delete is not None:
                    self.assertEqual(run.q.cmd.call_args_list,
                                     [call("device_del", id=target["id"])])
                else:
                    run.q.cmd.assert_not_called()
                trace = initial + (after_delete or "")
                expected_counts = (int(bool(initial)), 0, int(done in trace),
                                   int(bool(initial)), int(detach in trace))
                for event, expected in zip(("usb_uas_command", "usb_uas_write_ready",
                                           "usb_uas_scsi_complete", "scsi_disk_new_request",
                                           "usb_port_detach"), expected_counts):
                    self.assertIn("%s lines: %d" % (event, expected), output)
                self.assertIn("Last 30 trace lines:\n" + "".join(trace.splitlines(keepends=True)[-30:]),
                              output)
                if initial == unmatched:
                    self.assertNotIn("trace row 01", output)

    def test_unplug_needs_pending_target_io_at_deletion(self):
        run = self.fixture("")
        target = run.topo["by_role"]["plug"]
        run.a.uas_speed = "high"
        run.q = Mock()
        run.dir = "."
        ranges = [(256, 300)]
        target["copy_ranges"] = dict(read=ranges)
        command = "usb_uas_command dev 2, tag 0x1, lun 0, lun64 0x00000000-0x00000000\n"
        cdb = "scsi_disk_new_request Command: lun=0 tag=0x1 data=28 00 00 00 01 00 00 00 02 00\n"
        ready = "usb_uas_read_ready dev 2, tag 0x1\n"
        start = command + cdb + ready
        self.assertIn("scsi_disk_new_request", hostrun.unplug_trace_args(
            SimpleNamespace(part=5, scenario="unplug"), run.dir))
        done = "usb_uas_scsi_complete dev 2, tag 0x1, status 0x0, residue 0\n"
        delete = ('qmp_enter_device_del {"id":"%s"}\nusb_port_detach bus 0, port %s\n'
                  % (target["id"], target["port"]))
        for screen in (["Abort, Retry, Fail?"], ["1 file(s) copied", "C:\\>"]):
            with self.subTest(screen=screen), patch.object(hostrun, "screen_text", return_value=screen), \
                 patch("sys.stdout", StringIO()):
                run.unplug_trace = Mock(return_value=start + done)
                with patch.object(hostrun.time, "monotonic", side_effect=count(step=3)), \
                     patch.object(hostrun.time, "sleep"):
                    self.assertFalse(run.unplug_pending_io(target, "read", 0, DOS_BASELINE))
                run.q.cmd.assert_not_called()

        with patch.object(hostrun, "screen_text", return_value=READ_COPY) as screen, \
             patch.object(hostrun.time, "sleep") as sleep:
            # The read can be waiting in the backend before READ READY.
            run.unplug_trace = Mock(side_effect=[command + cdb, command + cdb + delete + done])
            self.assertTrue(run.unplug_pending_io(target, "read", 0, DOS_BASELINE))
            self.assertIn("READ READY not seen before detach", run.result["unplug_trigger"]["read"])
            self.assertEqual(run.q.cmd.call_args_list,
                             [call("device_del", id=target["id"])])
            screen.assert_called_once()
            sleep.assert_not_called()
        run.q.reset_mock()
        run.unplug_trace = Mock(side_effect=[command + cdb, command + cdb + ready + delete])
        with patch.object(hostrun, "screen_text", return_value=READ_COPY):
            self.assertTrue(run.unplug_pending_io(target, "read", 0, DOS_BASELINE))
        self.assertIn("READ READY seen before detach", run.result["unplug_trigger"]["read"])

        # Reusing the tag before QEMU accepts device_del cannot prove
        # the previously sampled request was pending at detach.
        run.q.reset_mock()
        run.unplug_trace = Mock(side_effect=[start, start + done + start + delete])
        with patch("sys.stdout", StringIO()), patch.object(hostrun, "open", mock_open(), create=True), \
             patch.object(hostrun, "screen_text", return_value=READ_COPY):
            self.assertFalse(run.unplug_pending_io(target, "read", 0, DOS_BASELINE))
        self.assertIn("sampled but completed before detach", run.result["unplug_trigger"]["read"])
        self.assertFalse(hostrun.pending_storage_io(start + done + delete, "read", ranges,
                                                       target["id"], str(target["port"])))
        for wrong in ("", cdb.replace("data=28", "data=12"), cdb.replace("data=28", "data=03"),
                      cdb.replace("0x1", "0x2"), cdb.replace("lun=0", "lun=1"),
                      cdb.replace("01 00 00 00", "00 00 00 00"),
                      cdb.replace("02 00", "80 00")):
            self.assertFalse(hostrun.pending_storage_io(command + wrong + ready + delete, "read",
                                                           ranges, target["id"], str(target["port"])))
        bot = "usb_msd_cmd_submit lun 0, tag 0x1, flags 0x00000080, len 10, data-len 1024\n"
        self.assertTrue(hostrun.pending_storage_io(bot + cdb + delete, "read", ranges,
                                                      target["id"], str(target["port"]), bot=True))
        self.assertFalse(hostrun.pending_storage_io(bot + cdb.replace("data=28", "data=12") + delete,
                                                       "read", ranges, target["id"], str(target["port"]), bot=True))
        self.assertFalse(hostrun.pending_storage_io(bot + delete, "read", ranges,
                                                       target["id"], str(target["port"]), bot=True))
        qmp, _, detach = delete.partition("\n")
        self.assertFalse(hostrun.pending_storage_io(start + qmp + "\n" + done + start + detach,
                                                    "read", ranges, target["id"], str(target["port"])))
        self.assertFalse(hostrun.pending_storage_io(start + delete, "write", ranges, target["id"], str(target["port"])))
        self.assertFalse(hostrun.pending_storage_io(start.replace("lun 0,", "lun 1,") + delete,
                                               "read", ranges, target["id"], str(target["port"])))
        self.assertFalse(hostrun.pending_storage_io(start + delete, "read", ranges, "different-device", str(target["port"])))

    def write_unplug_trace(self, target):
        command = ("usb_uas_command dev 2, tag 0x1, lun 0, lun64 0x00000000-0x00000000\n"
                   "scsi_disk_new_request Command: lun=0 tag=0x1 data=2a 00 00 00 01 00 00 00 02 00\n")
        ready = "usb_uas_write_ready dev 2, tag 0x1\n"
        done = "usb_uas_scsi_complete dev 2, tag 0x1, status 0x0, residue 0\n"
        detach_args = dict(path="/machine/peripheral/" + target["id"], property="attached", value=False)
        electrical = "qmp_enter_qom_set " + json.dumps(detach_args) + "\n"
        detach = "usb_port_detach bus 0, port %s\n" % target["port"]
        cleanup = "qmp_enter_device_del " + json.dumps(dict(id=target["id"])) + "\n"
        return command, ready, done, detach_args, electrical, detach, cleanup

    def test_streamed_write_is_pending_without_write_ready(self):
        run = self.fixture("")
        target = run.topo["by_role"]["plug"]
        cmd, _, done, _, electric, detach, cleanup = self.write_unplug_trace(target)
        pulled = electric + detach + cleanup
        for streams, trace, want in ((True, cmd + pulled, True), (False, cmd + pulled, False),
                                     (True, cmd + done + pulled, False)):
            self.assertEqual(hostrun.pending_storage_io(trace, "write", [(256, 300)], target["id"],
                                                        str(target["port"]), streams=streams), want)

    def test_unplug_issues_detach_before_checking_copy_screen(self):
        run = self.fixture("")
        run.dir = "."
        target = run.topo["by_role"]["plug"]
        target["copy_ranges"] = dict(read=[(256, 300)], write=[(256, 300)])
        cmd, ready, _, args, electric, detach, cleanup = self.write_unplug_trace(target)
        read_cmd = cmd.replace("data=2a", "data=28")
        bot_cmd = ("usb_msd_cmd_submit lun 0, tag 0x1, flags 0x00000080, len 10, data-len 1024\n"
                   + read_cmd.split("\n", 1)[1])
        for speed, direction, sample, unplug, copy in (
                ("high", "write", cmd + ready, electric + detach + cleanup, WRITE_COPY),
                ("high", "read", read_cmd, cleanup + detach, READ_COPY),
                ("full", "read", bot_cmd, cleanup + detach, READ_COPY),
                ("full", "write", bot_cmd.replace("0x00000080", "0x00000000").replace("data=28", "data=2a"),
                 cleanup + detach, WRITE_COPY)):
            run.a.uas_speed = speed
            electrical = speed == "high" and direction == "write"
            for baseline, after, cause in (
                    (DOS_BASELINE, copy, "matching request pending at detach"),
                    (DOS_BASELINE, copy + ["Abort, Retry, Fail?"], "matching request pending at detach"),
                    (DOS_BASELINE, copy + ["1 file(s) copied", DOS_BASELINE[0]], "COPY not active"),
                    (DOS_BASELINE, copy + ["1 file(s) copied"], "COPY not active"),
                    (DOS_BASELINE, copy + [DOS_BASELINE[0], "driver log"], "COPY not active"),
                    (DOS_BASELINE, [""], "COPY not active"),
                    (["Abort, Retry, Fail?"], copy, "critical-error prompt present before COPY")):
                with self.subTest(speed=speed, direction=direction, baseline=baseline, after=after):
                    events = Mock()
                    run.q = events.qmp
                    run.unplug_trace = events.trace
                    events.trace.side_effect = [sample, sample + unplug]
                    events.screen.return_value = after
                    with patch.object(hostrun, "screen_text", events.screen), \
                         patch.object(hostrun.time, "sleep", events.sleep), patch("sys.stdout", StringIO()):
                        self.assertEqual(run.unplug_pending_io(target, direction, 0, baseline),
                                         cause == "matching request pending at detach")
                    delete = call.qmp.cmd("device_del", id=target["id"])
                    expected = [call.trace(), call.qmp.cmd("qom-set", **args) if electrical else delete,
                                call.screen(run.q, os.path.join(run.dir, "unplug-%s-after.vga" % direction))]
                    if electrical:
                        expected.append(delete)
                    self.assertEqual(events.mock_calls, expected + [call.trace()])
                    self.assertEqual(run.result["unplug_after"][direction], after)
                    self.assertIn(cause, run.result["unplug_trigger"][direction])

    def test_write_needs_the_sampled_ready_request_at_electrical_detach(self):
        run = self.fixture("")
        run.a.uas_speed = "high"
        run.dir = "."
        target = run.topo["by_role"]["plug"]
        target.update(uas_bps=131072, copy_ranges=dict(write=[(256, 400)]))
        cmd, ready, done, args, electric, detach, cleanup = self.write_unplug_trace(target)
        small_ready = cmd + ready
        small_write = small_ready + done
        cmd = cmd.replace("00 02 00", "00 78 00")
        for before, after, passes in (
                (electric, detach + cleanup + done, True),
                (electric + done, detach + cleanup, False),
                (electric + done + cmd + ready, detach + cleanup, False),
                (electric.replace("false", "true"), detach + cleanup, False),
                (electric.replace(target["id"], "other"), detach + cleanup, False),
                (cleanup, detach, False),
                (electric + cleanup, detach, False)):
            with self.subTest(before=before, after=after):
                # Neither the command alone nor another tag's WRITE READY
                # can send QMP. The matching event sends both commands.
                samples = iter([small_ready, small_write + cmd, small_write + cmd + ready.replace("0x1", "0x2"),
                                small_write + cmd + ready])
                events = Mock()
                events.trace.side_effect = lambda: next(samples, small_write + cmd + ready + before + after)
                run.unplug_trace = events.trace
                run.q = events.qmp
                events.screen.return_value = WRITE_COPY
                with patch.object(hostrun.time, "monotonic", side_effect=count(step=2)), \
                     patch.object(hostrun, "screen_text", events.screen), \
                     patch.object(hostrun.time, "sleep", events.sleep), patch("sys.stdout", StringIO()) as stdout, \
                     patch.object(hostrun, "open", mock_open(), create=True):
                    self.assertEqual(run.unplug_pending_io(target, "write", 0, DOS_BASELINE), passes)
                self.assertEqual(events.mock_calls[:11], [
                    call.trace(), call.sleep(0.001), call.trace(), call.sleep(0.001),
                    call.trace(), call.sleep(0.001), call.trace(), call.qmp.cmd("qom-set", **args),
                    call.screen(run.q, os.path.join(run.dir, "unplug-write-after.vga")),
                    call.qmp.cmd("device_del", id=target["id"]), call.trace(),
                ])
                self.assertNotIn("completed at sample", run.result["unplug_trigger"]["write"])
                if not passes:
                    self.assertIn("Last 30 trace lines:", stdout.getvalue())
                    self.assertIn("usb_uas_write_ready lines:", stdout.getvalue())
                    self.assertIn("usb_port_detach lines: 1", stdout.getvalue())

    def test_unplug_retries_completed_requests_with_reused_tags(self):
        run = self.fixture("")
        target = run.topo["by_role"]["plug"]
        run.a.uas_speed = "high"
        run.dir = "."
        run.q = Mock()
        target["copy_ranges"] = dict(write=[(256, 300)])
        command, ready, completion, args, electric, detach, cleanup = self.write_unplug_trace(target)
        start = command + ready
        done = start + completion
        delete = electric + detach + cleanup
        unmatched = done.replace("data=2a", "data=28")
        for limit in (2, hostrun.UAS_UNPLUG_ATTEMPTS):
            with self.subTest(limit=limit):
                run.q.reset_mock()
                sample = unmatched + done * limit + start
                # The first completion appears in both samples; only a new
                # request counts, even when it uses the same UAS tag.
                events = Mock()
                events.trace.side_effect = [unmatched + done, sample, sample + delete]
                run.unplug_trace = events.trace
                events.attach_mock(run.q.cmd, "delete")
                events.screen.return_value = WRITE_COPY
                with patch.object(hostrun, "screen_text", events.screen), \
                     patch.object(hostrun.time, "sleep", events.sleep), patch("sys.stdout", StringIO()) as stdout, \
                     patch.object(hostrun, "open", mock_open(), create=True):
                    self.assertEqual(run.unplug_pending_io(target, "write", 0, DOS_BASELINE), limit == 2)
                cause = run.result["unplug_trigger"]["write"]
                self.assertEqual(cause.count("completed at sample"), limit)
                self.assertIn(cause, stdout.getvalue())
                expected = [call.trace(), call.sleep(0.001), call.trace()]
                if limit == 2:
                    expected += [call.delete("qom-set", **args),
                                 call.screen(run.q, os.path.join(run.dir, "unplug-write-after.vga")),
                                 call.delete("device_del", id=target["id"])]
                    self.assertIn("pending at detach", cause)
                else:
                    self.assertIn("retry limit reached", cause)
                expected.append(call.trace())
                self.assertEqual(events.mock_calls, expected)

    def test_bot_disconnect_needs_the_matching_outstanding_command(self):
        submit = "usb_msd_cmd_submit lun 0, tag 0x12, flags 0x00000080, len 10, data-len 512\n"
        complete = "usb_msd_cmd_complete status 0, tag 0x12\n"
        delete = 'qmp_enter_device_del {"id":"devsp"}\nusb_port_detach bus 0, port 1\n'
        submit += "scsi_disk_new_request Command: lun=0 tag=0x12 data=28 00 00 00 01 00 00 00 01 00\n"
        ranges = [(256, 300)]
        self.assertTrue(hostrun.pending_storage_io(submit + delete, "read", ranges, "devsp", "1", bot=True))
        self.assertFalse(hostrun.pending_storage_io(submit + complete + delete,
                                                    "read", ranges, "devsp", "1", bot=True))
        self.assertFalse(hostrun.pending_storage_io(submit + delete, "write", ranges, "devsp", "1", bot=True))

    def test_bot_trigger_rejects_completion_and_tag_reuse_before_qmp(self):
        run = self.fixture("")
        run.a.uas_speed = "full"
        run.dir = "."
        run.q = Mock()
        target = run.topo["by_role"]["plug"]
        target["copy_ranges"] = dict(read=[(256, 300)])
        submit = ("usb_msd_cmd_submit lun 0, tag 0x12, flags 0x00000080, len 10, data-len 512\n"
                  "scsi_disk_new_request Command: lun=0 tag=0x12 data=28 00 00 00 01 00 00 00 01 00\n")
        complete = "usb_msd_cmd_complete status 0, tag 0x12\n"
        delete = ('qmp_enter_device_del {"id":"%s"}\nusb_port_detach bus 0, port %s\n'
                  % (target["id"], target["port"]))
        replacement = submit.replace("01 00 00 00 01 00", "01 01 00 00 01 00")
        for between, expected in (("", True), (complete + replacement, False)):
            with self.subTest(between=between):
                run.unplug_trace = Mock(side_effect=[submit, submit + between + delete])
                with patch.object(hostrun, "screen_text", return_value=READ_COPY), \
                     patch("sys.stdout", StringIO()):
                    self.assertEqual(run.unplug_pending_io(target, "read", 0, DOS_BASELINE), expected)

    def test_marker_crlf_is_required_independently_of_header(self):
        self.assertIn("with a CR LF terminator", check_completion.__doc__)
        transcript = "FN 0021\nFNCALL: done\r\n"
        self.assertTrue(hostrun.complete_invocations(transcript, 1))
        self.assertFalse(hostrun.complete_invocations(transcript[:-2], 1))

    def test_probe_diagnostics_wording_remains_draft(self):
        record = (Path(__file__).resolve().parents[2] / "docs/design/0046-uas.md").read_text(encoding="ascii")
        section = record.split("## 8. Streamless DOS binding", 1)[1]
        self.assertIn("DRAFT wording: the new UAS storage binding", section)

    def test_readme_and_release_notes_wording(self):
        root = Path(__file__).resolve().parents[2]
        readme = (root / "README.md").read_text(encoding="ascii")
        release = (root / "docs/using/release-notes-0.1.0.0.md").read_text(encoding="ascii")
        self.assertIn("UAS (USB Attached SCSI) drives, at USB 2.0 and USB 3 speed", readme)
        tb = next(line for line in release.splitlines() if line.startswith("- **Thunderbolt and USB4.**"))
        self.assertNotIn("tested", tb)
        record = (root / "docs/testing/dos-host-contract-step10.md").read_text(encoding="ascii")
        self.assertIn("had build-host readings only", record)

    def test_descriptor_allowance_records_original_configuration_walks(self):
        roadmap = Path(__file__).resolve().parents[2] / "docs/roadmap.md"
        question = next(line for line in roadmap.read_text(encoding="ascii").splitlines()
                        if line.startswith("1153. "))
        self.assertIn("compact DOS view of at most 62 bytes", question)
        self.assertIn("still walk the original configuration", question)

    def test_unplug_copy_ranges_exclude_other_files_and_metadata(self):
        from tempfile import TemporaryDirectory

        # RDCU_UAS_RIG_TMP names the folder for the temporary image when the
        # system temporary folder is not to be used.
        root = os.environ.get("RDCU_UAS_RIG_TMP")
        if root:
            Path(root).mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(prefix="uas-fat-", dir=root) as work:
            image = Path(work) / "copy.img"
            source = b"S" * 4096
            hostrun.make_vol(str(image), 32, False, {"S8M.BIN": source, "OTHER.BIN": b"O" * 4096},
                             "RDCUCOPY")
            ranges = hostrun.unplug_copy_ranges(str(image))
            raw = image.read_bytes()
            self.assertEqual(b"".join(raw[lo * 512:hi * 512] for lo, hi in ranges["read"])[:len(source)],
                             source)
            other_lba = raw.index(b"O" * 512) // 512
            for lo, hi in ranges["read"] + ranges["write"]:
                self.assertGreater(lo, 63)
                self.assertFalse(lo <= other_lba < hi)
            self.assertTrue(ranges["write"])
            for lo, hi in ranges["read"]:
                self.assertFalse(any(lo < end and start < hi for start, end in ranges["write"]))

    def test_images_supply_distinct_lun_markers(self):
        run = self.fixture("")
        run.dir = "."
        with patch.object(hostrun, "SIZES", ()), patch("builtins.open", mock_open()), \
             patch.object(hostrun, "make_vol") as make_vol:
            run.make_sticks()
        stick = run.topo["by_role"]["plug"]
        images = {args[0]: args[3] for args, _ in make_vol.call_args_list}
        self.assertEqual(images[stick["img"]], {"PLUG.TXT": b"RDCU stick plug\r\n"})
        self.assertEqual(images[stick["lun1_img"]], {"LUN1.TXT": b"RDCU stick LUN 1\r\n"})

    def test_per_lun_io_and_host_comparisons(self):
        log = ("dos: blk: slot 3: a disk, LUN1\ndos: blk: disk1 part 0 -> E:\n"
               "dos: blk: slot 5: a disk, LUN0\ndos: blk: disk2 part 0 -> F:\n")
        run = self.fixture(log, write_fails=True)
        self.assertEqual(run.uas_lun_io(0), "F")
        evidence = run.result["uas_luns"]
        self.assertEqual([(e["slot"], e["letter"]) for e in evidence], [(5, "F"), (3, "E")])
        self.assertFalse(evidence[0]["write"])
        self.assertTrue(evidence[1]["write"])
        self.assertIn("COPY E:\\LUN1.TXT C:\\RDCU\\LUN1.BIN", run.commands)
        self.assertIn("COPY C:\\RDCU\\LUN1.BIN E:\\UASWR.TXT", run.commands)

        stick = run.topo["by_role"]["plug"]
        stick.update(img="lun0.img", lun1_img="lun1.img")
        run.disk = "dos.img"
        # Both files on C: are distinct. Write evidence on the wrong disk fails.
        expected = (b"RDCU stick plug\r\n", b"RDCU stick LUN 1\r\n")
        with patch.object(hostrun, "get_file", side_effect=expected), \
             patch.object(hostrun, "get_vol", return_value=expected[0]):
            run.uas_lun_compare()
        self.assertTrue(evidence[0]["host_write"])
        self.assertTrue(evidence[1]["host_read"])
        self.assertFalse(evidence[1]["host_write"])


if __name__ == "__main__":
    unittest.main()
