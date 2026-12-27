"""Altered copies of the guest rigs' capture and screen checks, run by keylogtest.py (design record
0003): each must fail an assertion of it. Needs no guest."""

import argparse
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import altpar  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))

# what is wrong in the copy, the expected assertion, its file, the text as it stands, the altered text
ALTERATIONS = [
    ('a failed COPY counts', 'bios-copy', 'readrun.py',
     'crit == 0 and H.copied(H.command_output(txt, before, command.lower())))',
     'crit == 0 and H.command_matches(txt, before, command.lower()))'),
    ('0 file(s) copied counts', 'copy-result', 'hostrun.py',
     '[1-9]\\d* file',
     '\\d+ file'),
    ('an error after =>> counts', 'copy-result', 'hostrun.py',
     'or all(re.fullmatch',
     'or any(re.fullmatch'),
    ('COPY checks take any word', 'copy-command', 'hostrun.py',
     'and not copied(output):',
     'and False:'),
    ('the notice stays at the prompt', 'serial-screen-echo', 'hostrun.py',
     '    if screen_log:\n        rows',
     '    if False:\n        rows'),
    ('the core prefix unknown', 'serial-screen-echo', 'hostrun.py',
     '(?:usbnt|dos|shell)',
     '(?:dos|shell)'),
    ('a wrapped line joined', 'serial-screen-echo', 'hostrun.py',
     'if wrapped or (held',
     'if (held'),
    ('a blank row does not end a full one', 'serial-screen-echo', 'hostrun.py',
     '            wrapped = False\n            continue',
     '            continue'),
    ('log lines looked for in every run', 'version-echo', 'hostrun.py',
     '    if screen_log:\n        rows',
     '    if True:\n        rows'),
    ('any critical error is the refusal', 'bios-read-refusal', 'readrun.py',
     'refused and not H.copied(',
     'crit > 0 and not H.copied('),
    ('the batch judged from the whole screen', 'apm-batch-answer', 'apmrun.py',
     'q = self.qrow(output[-2:]) if done',
     'q = self.qrow(rows) if done'),
    ('a missing program passes', 'missing-program', 'hostrun.py',
     'bad command or file ?name',
     'no such words'),
    ('the text with a log after it refused', 'serial-screen-echo', 'hostrun.py',
     '        if screen_log:\n            # a line of the log can',
     '        if False:\n            # a line of the log can'),
    ('a stale question is the refusal', 'bios-read-refusal', 'readrun.py',
     'for r in rr[echo + 1:])',
     'for r in rr)'),
    ('a write is the refusal', 'bios-read-refusal', 'readrun.py',
     'error reading from drive {0}:',
     'error \\w+ (?:from|to) drive {0}:'),
    ('the arming call ends the batch', 'apm-stale-end', 'apmrun.py',
     'rows[-1:] == ["APM END"]',
     '"APM END" in rows'),
    ('any row with =>> is a copy', 'copy-result', 'hostrun.py',
     '\\S+ =>> \\S+',
     '.* =>> .*'),
    ('the Q call judged from the whole screen', 'apm-prompt-answer', 'apmrun.py',
     'return ok, lines, output or []',
     'return ok, lines, rows'),
    ('any text taken for the typed part', 'serial-screen-echo', 'hostrun.py',
     'if log and command.startswith(typed):',
     'if log:'),
    ('an earlier answer counts', 'apm-prompt-cycle', 'apmrun.py',
     'if log.count(TIMED_MADE) == 1 and log.count(TIMED_BACK) == 1:',
     'if True:\n                return True, log\n            if 0:'),
    ('two attempts count', 'apm-batch-suspend', 'apmrun.py',
     'if log.count(TIMED_MADE) == 1 and log.count(TIMED_BACK) == 1:',
     'if TIMED_MADE in log and TIMED_BACK in log:'),
    ('two returns count', 'apm-batch-suspend', 'apmrun.py',
     ' and log.count(TIMED_BACK) == 1:',
     ' and TIMED_BACK in log:'),
    ('a refusal counts', 'apm-batch-suspend', 'apmrun.py',
     'r"CF=0 AH=(',
     'r"CF=[01] AH=('),
    ('a hook passed by counts', 'apm-batch-suspend', 'apmrun.py',
     'and apm_order(log[begin:end], APM_STOP_ACK, APM_BIOS)',
     ''),
    ('no start counts', 'apm-prompt-cycle', 'apmrun.py',
     'and apm_cycles(log[begin:], self.controllers)):',
     '):'),
    ('the late start not waited for', 'apm-batch-suspend', 'apmrun.py',
     'def timed_served(self, n0, q, timeout=20):',
     'def timed_served(self, n0, q, timeout=0):'),
    ('the prompt leg takes the answer alone', 'apm-prompt-cycle', 'apmrun.py',
     'CF=0"], new = self.timed_served(n0, q)',
     'CF=0"], new = bool(q) and q["timed_made"] and q["timed_cf"] == 0, unweave(self.log()[n0:])'),
    ('the two answers not compared', 'apm-batch-suspend', 'apmrun.py',
     ' == q["timed_ah"]',
     ''),
    ('the log read unwoven', 'apm-wrapped-cycle', 'apmrun.py',
     '            log = unweave(self.log()[n0:])',
     '            log = self.log()[n0:]'),
    ('a joined row measured', 'serial-screen-echo', 'hostrun.py',
     '            row, held = held + row, None',
     '            row, held = held + row, None\n            full = len(row) >= 80'),
    ('the BIOS answer not compared', 'apm-batch-suspend', 'apmrun.py',
     'and bios.group(0).rstrip().endswith(", CF=0 AH=" + back.group(1))',
     ''),
    ('the log read again', 'apm-prompt-cycle', 'apmrun.py',
     'apm_cycles(new, self.controllers)\n        self.res["steps"]["timed',
     'apm_cycles(unweave(self.log()[n0:]), self.controllers)\n        self.res["steps"]["timed'),
    ('a copy that was made is a refusal', 'bios-read-refusal', 'readrun.py',
     'refused and not H.copied(H.command_output(txt, before, command.lower())))',
     'refused)'),
    ('=> taken for a prompt', 'copy-result', 'hostrun.py',
     '(?<!=)>',
     '>'),
    ('a CD copy not readable on the host passes', 'cd-copy-result', 'cdrun.py',
     '            g.ck["the copy read on the host equal to its source"] = False\n',
     ''),
    ('an option of the CD guest left out', 'cd-options', 'cdrun.py',
     ', "floppy"):',
     '):'),
    ('missing key events allowed', 'capture-missing', 'hostrun.py',
     'if keys != expected:', 'if any(event not in expected for event in keys):'),
    ('extra key events allowed', 'capture-extra', 'hostrun.py',
     'if keys != expected:', 'if any(event not in keys for event in expected):'),
    ('key events unordered', 'capture-order', 'hostrun.py',
     'if keys != expected:', 'if sorted(keys) != sorted(expected):'),
    ('the screen substitutes for the capture', 'capture-screen-only', 'hostrun.py',
     'expected.matches(window, reset=until_reset)', 'not window or expected.matches(window, reset=until_reset)'),
    ('a missing capture treated as empty', 'capture-unavailable', 'hostrun.py',
     'captures[path] = str(exc)', 'captures[path] = []'),
    ('keys before the input counted', 'capture-all', 'hostrun.py',
     'start <= stamp < end', 'stamp < end'),
    ('keys after the input counted', 'capture-all', 'hostrun.py',
     'start <= stamp < end', 'start <= stamp'),
    ('packets from the wrong pipe or direction counted', 'capture-reports', 'hostrun.py',
     'rec[8:11] != b"C\\x01\\x81"', 'False'),
    ('failed transfers counted', 'capture-reports', 'hostrun.py',
     ' or rec[28:32] != bytes(4)', ''),
    ('a held key makes at each report', 'capture-reports', 'hostrun.py',
     'if key not in held:', 'if True:'),
    ('the chord mask is ignored', 'capture-modifier-mask', 'hostrun.py',
     'if keys != expected:', 'if [e[:2] for e in keys] != [e[:2] for e in expected]:'),
    ('modifier edges are ignored', 'capture-modifier-edge', 'hostrun.py',
     'if unused != mask:', 'if False:'),
    ('modifier edges counted apart from their strokes', 'capture-stroke-modifiers', 'hostrun.py',
     '        held = unused = 0',
     '        if not reset:\n'
     '            mods = [event[:2] for event in events if event[0] >= 0xE0]\n'
     '            wanted = [(0xE0 + bit, edge) for _, down, mask in expected if down\n'
     '                      for bit in range(8) if mask & (1 << bit) for edge in (True, False)]\n'
     '            return sorted(mods) == sorted(wanted)\n'
     '        held = unused = 0'),
    ('the capture closes on a fixed delay', 'capture-late-release', 'hostrun.py',
     'self.wait_key_release(path, start, expected)', 'time.sleep(0.25)'),
    ('the banner stands in for a USB restart chord', 'capture-restart-screen-only', 'hostrun.py',
     'expected.matches(window, reset=until_reset)', 'until_reset or expected.matches(window)'),
    ('a restart chord after reset counts', 'capture-restart-after-reset', 'hostrun.py',
     'end = self.q.reset_at or start', 'end = time.time_ns() // 1000'),
    ('a restart still requires the release', 'capture-restart-make-only', 'hostrun.py',
     'expected.matches(window, reset=until_reset)', 'expected.matches(window)'),
    ('the restart carries held keys into the next boot', 'capture-restart-held-state', 'hostrun.py',
     'if reset_at is not None and stamp >= reset_at:', 'if False:'),
    ('rollover and short reports taken as keys', 'capture-unusable-report', 'hostrun.py',
     'if len(report) != 8 or report[1] or any(0 < key <= 3 for key in report[2:]):', 'if False:'),
    ('the lock states are compared without order', 'capture-led-order', 'hostrun.py',
     'first == expected_led_reports(self.result["lock_presses"])',
     'sorted(first) == sorted(expected_led_reports(self.result["lock_presses"]))'),
    ('the lock sequence can miss or repeat a state', 'capture-led-order', 'hostrun.py',
     'first == expected_led_reports(self.result["lock_presses"])',
     'all(a == b for a, b in zip(first, expected_led_reports(self.result["lock_presses"])))'),
    ('failed LED completions count', 'capture-led-completion', 'hostrun.py',
     ' and rec[28:32] == bytes(4):', ':'),
    ('LED completions for a different URB count', 'capture-led-urb-id', 'hostrun.py',
     'urb = rec[:8]', 'urb = b""'),
    ('the LED request setup is ignored', 'capture-led-zero-id', 'hostrun.py',
     ' and rec[40:48] == b"\\x21\\x09\\x00\\x02\\x00\\x00\\x01\\x00"', ''),
    ('the replug uses the original capture', 'capture-replug', 'hostrun.py',
     'port=port, pcap=p2', 'port=port, pcap=p1'),
    ('the mouse rig omits its keyboard capture', 'capture-part7', 'hostrun.py',
     'devices = ["usb-kbd,id=kbd,bus=hc0.0,port=%s,pcap=%s" % (kp, pcap)]',
     'devices = ["usb-kbd,id=kbd,bus=hc0.0,port=%s" % kp]'),
    ('the APM and restart capture windows are left unchecked', 'apmrun-capture-all', 'apmrun.py',
     '        self.check_keyboard(self.res)\n', ''),
    ('the APM and restart capture windows always pass', 'apmrun-capture-missing', 'hostrun.py',
     'result["checks"][label] = expected.matches(window, reset=until_reset)',
     'result["checks"][label] = label.endswith(": typed on the USB keyboard") or '
     'expected.matches(window, reset=until_reset)'),
    ('the restart rig requires the chord release', 'rstrun-chord-make-only', 'rstrun.py',
     'self.keyboard_window("Ctrl+Alt+Del", until_reset=True)',
     'self.keyboard_window("Ctrl+Alt+Del")'),
    ('a stop window leaves keys held in the decoder', 'rst-stacks0-confirmed', 'apmrun.py',
     'reset_times=sorted([*self.q.reset_times, *stop_ends])', 'reset_times=self.q.reset_times'),
    ('a stop window requires the Enter release', 'rst-measure-confirmed', 'hostrun.py',
     '        if self.stop:\n', '        if False and self.stop:\n'),
    ('a stop window can omit the Enter make too', 'rst-measure-missing-make', 'hostrun.py',
     '        if keys != expected:',
     '        if keys != expected and not (self.stop and keys == expected[:-1]):'),
    ('mask-owed USB stays down after the driver and keyboard return', 'rst-owed-recovery', 'rstrun.py',
     '            if recovered:\n                self.usb_down = False\n', ''),
    ('a new loading alone ends the USB exclusion', 'rst-owed-recovery', 'rstrun.py',
     '                H.HIDDEV + "keyboard", n0 + k, 30)', '                "", n0 + k, 30)'),
    ('a restart chord is accepted until the last reset', 'rstrun-chord-between-resets', 'apmrun.py',
     'next((stamp for stamp in self.q.reset_times if stamp >= start), start)',
     'self.q.reset_times[-1] if self.q.reset_times else start'),
    ('keyboard reports only clear held keys at the last reset', 'rstrun-chord-held-before-earlier-reset', 'apmrun.py',
     'reset_times=sorted([*self.q.reset_times, *stop_ends])',
     'reset_times=sorted([*self.q.reset_times[-1:], *stop_ends])'),
    ('interrupted input loses its capture verdict', 'capture-interrupted', 'apmrun.py',
     '            H.keyboard_check_not_run(self.res, label, "USB keyboard input window incomplete")\n', ''),
    ('the timed batch is typed outside the capture', 'apm-copy-capture', 'apmrun.py',
     '        self.type_command(command, label, stop=True)\n        t0', '        H.type_text(self.q, command + "\\n")\n        t0'),
    ('batch retries are typed outside the capture', 'apm-retry-capture', 'apmrun.py',
     'self.keyboard_window("%s retry %d" % (label, retries), wait_release=False)',
     '__import__("contextlib").nullcontext(self.q)'),
    ('the retry waits for release after its three-second delay', 'apm-retry-time', 'apmrun.py',
     '"%s retry %d" % (label, retries), wait_release=False', '"%s retry %d" % (label, retries)'),
    ('the retry capture closes before its delay', 'apm-retry-capture', 'apmrun.py',
     '                    time.sleep(3)\n                continue', '                time.sleep(3)\n                continue'),
    ('INT 19h is typed outside the capture', 'rst-measure-confirmed', 'rstrun.py',
     '        self.type_command("C:\\\\RDCU\\\\RTCSTOP B", "INT 19h", stop=True, settle=15)',
     '        H.type_text(self.q, "C:\\\\RDCU\\\\RTCSTOP B\\n")'),
    ('the normal restart skips the INT 19h capture', 'rst-normal-confirmed', 'rstrun.py',
     '        self.type_int19()\n        new = self.log()[n0:]\n        k = new.find(loading)\n'
     '        self.stop_seen("INT 19h", new[:k] if k >= 0 else new, "int19", s0, self.syncs())\n'
     '        self.res["vector_lines"]',
     '        H.type_text(self.q, "C:\\\\RDCU\\\\RTCSTOP B\\n")\n        new = self.log()[n0:]\n'
     '        self.res["vector_lines"]'),
    ('K then B is typed outside the capture', 'rst-k-then-b-confirmed', 'rstrun.py',
     '        self.type_command("C:\\\\RDCU\\\\KB", "K then B", stop=True, settle=15)',
     '        H.type_text(self.q, "C:\\\\RDCU\\\\KB\\n")'),
    ('the first mask-owed suspend bypasses its capture', 'apm-owed-stop', 'apmrun.py',
     'self.keyboard_window(label, stop=stop) as keyboard:\n'
     '            H.type_text(keyboard, text + "\\n")\n            t0',
     '(__import__("contextlib").nullcontext(self.q) if label == "owed suspend 1" else '
     'self.keyboard_window(label, stop=stop)) as keyboard:\n'
     '            H.type_text(keyboard, text + "\\n")\n            t0'),
    ('the mask-owed restart stop bypasses its capture', 'rst-owed-stop', 'apmrun.py',
     'self.keyboard_window(label, stop=stop) as keyboard:\n'
     '            H.type_text(keyboard, text + "\\n")\n            t0',
     '(__import__("contextlib").nullcontext(self.q) if label == "not made" and stop else '
     'self.keyboard_window(label, stop=stop)) as keyboard:\n'
     '            H.type_text(keyboard, text + "\\n")\n            t0'),
    ('the mask-owed INT 19h bypasses its capture after recovery', 'rst-owed-recovery', 'rstrun.py',
     '        self.type_int19()\n        new = self.log()[n0:]\n        k = new.find(loading)\n'
     '        self.stop_seen("INT 19h", new[:k] if k >= 0 else new, "int19", s0, self.syncs())\n'
     '        vec =',
     '        H.type_text(self.q, "C:\\\\RDCU\\\\RTCSTOP B\\n")\n        new = self.log()[n0:]\n        vec ='),

]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--work", required=True)
    a = ap.parse_args()
    work = os.path.abspath(a.work)

    def one(item):
        n, (what, assertion, name, old, new) = item
        d = os.path.join(work, "a%02d" % n)
        shutil.rmtree(d, ignore_errors=True)
        shutil.copytree(HERE, d, ignore=lambda _, names: [x for x in names if not x.endswith(".py")])
        path = os.path.join(d, name)
        with open(path, encoding="ascii") as f:
            text = f.read()
        if text.count(old) != 1:
            print("keylogalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), name))
            return 1
        with open(path, "wb") as f:
            f.write(text.replace(old, new).replace("\n", "\r\n").encode("ascii"))
        r = altpar.run([sys.executable, "-B", os.path.join(d, "keylogtest.py")],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        out = r.stdout.decode("ascii", "replace")
        if r.returncode == 0 or re.search(r"^AssertionError: " + re.escape(assertion) + r"(?::|\r?$)", out, re.M) is None:
            print("keylogalter: %d (%s): expected assertion %s, exit %d:\n%s" % (n, what, assertion, r.returncode, out))
            return 1
        print("keylogalter: %d (%s): failed as it must" % (n, what))
        return 0

    rcs = altpar.run_ordered(one, enumerate(ALTERATIONS, 1), altpar.jobs_from(a),
                             suite="keylogalter", name=lambda item: item[1][0])
    if rcs is None:
        sys.exit(130)
    bad = sum(rcs)
    print("keylogalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
