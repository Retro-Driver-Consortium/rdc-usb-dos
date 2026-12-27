#!/usr/bin/env python3
"""wfwrun.py - the download on MS-DOS 6.22 with Windows for Workgroups 3.11, whose files Setup
leaves alone: 01 install, 02 /SHOW, 02R install over it, 03 uninstall, 04 an earlier build
installed, 05 upgraded, 06 uninstalled, 07 installed, Windows started with WIN and left, a
restart, 08 uninstalled. distrun.py's helpers and states; same arguments."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import distrun
from distrun import OLD_SETUP, REMOVE, SET, SETUP


class Wfw(distrun.Dist):
    windows_edited = False
    windows_name = "Windows for Workgroups 3.11"

    def plan(self):
        return [
            ("01", [], SETUP + " /Y" + SET),
            ("02", [], SETUP + " /SHOW"),
            ("02R", [], SETUP + " /Y"),
            ("03", [], REMOVE + " /Y"),
            ("04", [], OLD_SETUP),
            ("05", [], SETUP + " /Y"),
            ("06", [], REMOVE + " /Y"),
            ("06B", ["DEL C:\\*.RDU"], None),
            ("07", [], SETUP + " /Y"),
        ]

    def last(self):
        return ("08", [], REMOVE + " /Y")

    def check(self):
        c, st, base = self.res["checks"], self.states, self.states["00"]
        self.installed("01", "01 installed", user=True)
        self.shown("02", "01")
        self.rerun("02R", "02")
        self.as_before("03", "03 removed")
        self.old_installed("04")
        self.upgraded("05")
        self.removed_old("06", "04")
        c["the rig: everything put back before 07"] = not st["06B"].changed(base)
        self.installed("07", "07 installed for the restart")
        # what Windows wrote in its own session is Windows' own: in "changed" of the result, not judged
        c["08 removed after the restart: exit 0"] = self.code["08"] == 0
        c["08 every file and folder outside Windows as it was"] = not st["08"].changed(base, "/WINDOWS")
        c["08 Windows as its session left it, no file of it written"] = \
            not {p for p in st["08"].changed(st["W"]) | st["08"].wrote(st["W"]) if p.startswith("/WINDOWS")}


if __name__ == "__main__":
    sys.exit(distrun.main(Wfw))
