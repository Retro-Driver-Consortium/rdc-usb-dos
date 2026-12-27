"""Validate complete COMM timing captures and convert PIT cycles to milliseconds."""
import argparse
from pathlib import Path

HZ = 1193182
DELAY = 9546
DURATION = 30 * HZ
CASES = ("native", "busy-sim", "timeout-sim", "chain")
PHASES = ("system", "user", "system-load", "user-load")
MODES = {"30rm": (3, 0, 0), "30sm": (3, 0, 1), "31sm": (3, 10, 1)}


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


class Capture:
    def __init__(self, data):
        self.rows = iter(data.splitlines())
        self.summary = []

    def row(self, prefix, fields):
        row = next(self.rows, "").split()
        require(row[:len(prefix)] == list(prefix) and len(row) == len(prefix) + fields,
                f"expected {' '.join(prefix)}, got {' '.join(row) or 'end of file'}")
        numbers = row[len(prefix):]
        require(all(x.isascii() and x.isdecimal() and len(x) <= 10 for x in numbers),
                f"invalid decimal fields in {' '.join(row)}")
        return tuple(map(int, numbers))

    def stats(self, prefix, fields):
        n, low, high, total, *extra = self.row(prefix, fields + 4)
        require(n and low <= high and
                (n - 1) * low + high <= total <= (n - 1) * high + low,
                f"inconsistent statistics for {' '.join(prefix)}")
        return n, low, high, total, extra

    def calls(self, name, fixed_count=None):
        count = 0
        for fn in range(3):
            prefix = ("I", name, str(fn))
            n, low, high, total, fields = self.stats(prefix, 5)
            mean, both, either, busy, timeout = fields
            require(fixed_count is None or n == fixed_count, f"{name}/{fn}: bad sample count")
            require(mean == total // n, f"{name}/{fn}: bad mean")
            require(0 <= both <= either <= 255 and not both & ~either,
                    f"{name}/{fn}: inconsistent status bits")
            require(busy <= n and timeout <= n and
                    bool(both & 128) == (busy == 0) and bool(either & 128) == (busy < n) and
                    bool(both & 1) == (timeout == n) and bool(either & 1) == (timeout > 0),
                    f"{name}/{fn}: inconsistent status counts")
            if name in ("busy-sim", "timeout-sim"):
                require(both == either == (16 if name == "busy-sim" else 17),
                        f"{name}/{fn}: synthetic status missing")
            if name in ("chain", "system-load", "user-load"):
                # PIT mode 3 in bare DOS resolves to two input clocks.
                require(low >= DELAY - 2, f"{name}/{fn}: hook delay missing")
            self.summary.append(
                f"{name} AH={fn:02X} n={n} min={ms(low):.3f} max={ms(high):.3f}"
                f" mean={ms(total / n):.3f} ms status AND/OR={both:02X}/{either:02X}"
                f" busy={busy} timeout={timeout}"
            )
            count += n
        return count

    def intervals(self, name, elapsed):
        n, low, high, total, extra = self.stats(("T", name), 3)
        late40, late60, tail = extra
        require(late60 <= late40 <= n, f"{name}: inconsistent late count")
        for threshold, late in ((40, late40), (60, late60)):
            limit = HZ * threshold // 1000
            require((high > limit) == (late > 0) and (low > limit) == (late == n),
                    f"{name}: late count contradicts extrema")
            require(late * (limit + 1) + (n - late) * low <= total
                    <= late * high + (n - late) * limit,
                    f"{name}: late count contradicts total")
        require((total + tail == elapsed) if name != "post" else (tail == 0 and high <= elapsed),
                f"{name}: inconsistent phase boundary")
        result = f"{name} n={n} min={ms(low):.3f} max={ms(high):.3f} mean={ms(total / n):.3f} ms"
        result += f" >40ms={late40} >60ms={late60}"
        if name != "post":
            result += f" trailing gap={ms(tail):.3f} ms"
        if name == "task":
            burst = (max(high, tail) * 11520 + HZ - 1) // HZ
            result += f" burst={burst} bytes/direction"
        self.summary.append(result)
        return n

    def finish(self):
        self.row(("END",), 0)
        require(next(self.rows, None) is None, "data after END")
        return self.summary


def ms(ticks):
    return ticks * 1000 / HZ


def dos_summary(data):
    capture = Capture(data)
    capture.row(("D", "1"), 0)
    for name in CASES:
        capture.calls(name, 16)
    return capture.finish()


def win_summary(data, mode):
    capture = Capture(data)
    version = capture.row(("P", "1"), 3)
    require(version == MODES[mode], f"unexpected Windows version or mode {version}")
    for name in CASES:
        capture.calls(name, 16)
    for phase in PHASES:
        duration, failed = capture.row(("W", phase), 2)
        require(DURATION <= duration < DURATION + HZ * 5, f"{phase}: invalid window")
        capture.summary.append(f"{phase} duration={ms(duration):.3f} ms")
        system = phase.startswith("system")
        if system:
            callbacks = capture.intervals("callback", duration)
        tasks = capture.intervals("task", duration)
        if system:
            posts = capture.intervals("post", duration)
            require(posts == tasks and posts + failed <= callbacks, f"{phase}: post accounting")
            capture.summary.append(f"failed posts={failed} unserviced posts={callbacks - posts - failed}")
        else:
            require(failed == 0, f"{phase}: unexpected SYSTEM post failures")
        if phase.endswith("-load"):
            require(capture.calls(phase) == tasks, f"{phase}: missing BIOS calls")
    return capture.finish()


def self_test():
    here = Path(__file__).parent
    dos = (here / "timdos.txt").read_text(encoding="ascii")
    win = (here / "timfixture.txt").read_text(encoding="ascii")
    answer = dos_summary(dos)
    require(len(answer) == 12 and "busy=16 timeout=16" in answer[6], "DOS fixture summary")
    answer = win_summary(win, "31sm")
    require(any(">40ms=2 >60ms=1" in line for line in answer), "late count summary")
    require(any("burst=344558 bytes/direction" in line for line in answer), "burst summary")
    variants = (
        (dos_summary, dos[:-4]),
        (dos_summary, dos.replace("16 16 16 0", "16 16 15 0", 1)),
        (dos_summary, dos.replace("9600 9600 153600 9600", "9590 9600 153600 9600", 1)),
        (lambda s: win_summary(s, "31sm"), win.replace("P 1 3 10 1", "P 1 3 0 1")),
        (lambda s: win_summary(s, "31sm"), win.replace("168000 2 1", "168000 0 0", 1)),
        (lambda s: win_summary(s, "31sm"), win.replace("W system 35795500 0", "W system 1 0")),
        (lambda s: win_summary(s, "31sm"), win.replace("W system 35795500 0", "W system 35795500 2")),
        (lambda s: win_summary(s, "31sm"), win + "EXTRA\n"),
    )
    for parse, data in variants:
        try:
            parse(data)
        except ValueError:
            continue
        raise ValueError("altered timing fixture was accepted")
    print(f"timing summary: 2 good fixtures, {len(variants)} altered captures refused")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--mode", choices=MODES)
    parser.add_argument("dos", type=Path, nargs="?")
    parser.add_argument("win", type=Path, nargs="?")
    args = parser.parse_args()
    try:
        if args.self_test:
            self_test()
            return 0
        if not (args.dos and args.win and args.mode):
            parser.error("use --self-test or supply --mode MODE DOS WIN")
        print("DOS LPT1")
        print("\n".join(dos_summary(args.dos.read_text(encoding="ascii"))))
        print("\nWindows LPT1", args.mode)
        print("\n".join(win_summary(args.win.read_text(encoding="ascii"), args.mode)))
    except (OSError, ValueError) as exc:
        print(f"timing capture refused: {exc}")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
