# Windows 3.0 enhanced mode on an emulated xHCI

Task 7.11 and its reading, task 7.11-R; issue 0020. Every reading here is an
emulator reading made with `tests/dos-host/enhancedrun.py` on QEMU 11.1 with its
own firmware, `-machine pc,usb=off -cpu pentium`, TCG, MS-DOS 6.22. Nothing here
was read on a real machine.

The rig's system management mode setting, because a record of such a reading names
it (`docs/testing/test-plan.md`, "Emulators"): `--smm auto` (the default) adds
`smm=off` to the machine only where the command line has an xHCI and a USB
keyboard, mouse or tablet from boot, and otherwise leaves the machine's default,
in which the firmware has the mode; `--smm off` always adds it; `--smm on` adds
nothing, so it is the default. In the tables, "mode off" is `smm=off` on the
command line and "default mode" is no `smm=` option.

## At the pin

The core 0.43 pin readings (`docs/testing/dos-pin.md` names the DOS and core
builds; the emulator's exact build was not recorded here): MS-DOS 6.22 with
Windows 3.0 in `C:\WINDOWS` (16 MB, `/WINVXD:30`) or Windows 3.1 (32 MB,
`/WINVXD:31`), one controller model per run. The Windows 3.0 leg stopped on
`qemu-xhci` with a USB keyboard from boot and the mode off: the DOS driver stopped
the controller at `1605h`, Windows showed its logo, and the DOS prompt came back
without Program Manager and without a `1606h` line in the driver's log. The leg
passed on UHCI, OHCI and EHCI (default mode), and the Windows 3.1 leg passed on all
four. The previous pin at the same DOS tree stopped the same way.

## Follow-up readings, Windows 3.0

MS-DOS 6.22, Windows 3.0 in `C:\WINDOWS`, 16 MB unless a row says 32,
`/WINVXD:30` where the DOS driver is loaded and `/NOVXD` where a row says so. The
emulator's build and the DOS driver's build of these runs were not recorded; they
are the build of the pin readings or newer. Counts are per row; "not kept" is a
count that was not written down. With no DOS driver there is no driver log, and the
rig's check is the Program Manager witness the Windows test program writes. "Stops"
is the stop described above.

| Reading | Result |
|---|---|
| Driver with the VxD, `qemu-xhci`, keyboard at boot, mode off | Stops in every run (count not kept; at least ten) |
| The same with `/NOVXD` and no RDCU VxD in Windows | Stops in every run (count not kept) |
| The same, `nec-usb-xhci` | Stops (one run) |
| The same, `qemu-xhci`, 32 MB | Stops (one run) |
| No DOS driver, `qemu-xhci`, keyboard at boot, mode off | No Program Manager; the return to DOS not observed (two runs at 16 MB, one at 32 MB) |
| The same on `nec-usb-xhci` | No Program Manager; the return to DOS not observed (one run) |
| No DOS driver, UHCI, OHCI or EHCI, default mode | Program Manager reached (one run each) |
| No DOS driver, UHCI, mode off | Program Manager reached (one run) |
| No DOS driver, `qemu-xhci`, no keyboard at boot, mode off | Program Manager reached (one run) |
| No DOS driver, `qemu-xhci`, no keyboard at boot, default mode | Program Manager reached (two runs) |
| No DOS driver, `qemu-xhci`, keyboard at boot, default mode (`--smm on`) | The prompt does not come back (one run); consistent with issue 0004, not shown to be it |
| Driver, `/NOVXD`, `qemu-xhci`, keyboard at boot, default mode (`--smm on`) | `1605h` is not reached (one run) |
| Driver, `qemu-xhci`, keyboard attached after DOS had booted, default mode, with the VxD and with `/NOVXD` | Program Manager reached and the prompt back (one run each) |

So the driver is not the cause: Windows 3.0 does not reach Program Manager the same way with the driver
absent (the call trace below shows the same exit). What separates stopping from starting, among these readings, is a USB
keyboard on the xHCI when the emulator's firmware starts. The mechanism inside the
firmware was not found; its polling of such a device through system management mode
is traced in issue 0004, and the Windows 3.0 stop with the mode off is a different
symptom whose mechanism is unknown.

## A DOS call trace

Made with a temporary tracer (a DOS program hooking INT 21h, 2Fh and 15h and writing
to the emulator's debug console) that was added to the rig and removed again before
the end of this branch; its configuration was `qemu-xhci`, the driver loaded with
`/NOVXD`, keyboard at boot, mode off, against the same with UHCI; the traced
revision of the tracer is not kept. It shows the same INT 21h and INT 2Fh calls in
both until `WIN386.EXE` asks for the free disk space of drive C (INT 21h AH=36h)
after the attributes of `WIN386.SWP`. The UHCI start then creates the swap file; the
stopping one calls INT 2Fh AX=4310h, then `1606h`, then ends with INT 21h AH=4Ch and
AL=FFh, with no message on the screen. (The `1606h` here is Windows' own call in the
trace; the driver's log has no line for it in the stopping runs of the driver.) The
BIOS disk reads of that call, seen in QEMU's trace of its IDE device, stop part way
through the table; in two traced runs they stopped 0.11 s after Windows' keyboard
controller check, whatever number of sectors had been read by then. A variant of the
tracer that also hooked every BIOS disk call slowed the start and in that one
reading Windows started; that reading is not counted.

## What changed

`tests/dos-host/enhancedrun.py`, on the `--leg` runs that load the driver on the xHCI
controllers (`xhci` and `nec`), boots DOS without the USB keyboard and attaches it
after DOS has reached its prompt, before the stick is attached and Windows is
launched; on UHCI, OHCI and EHCI the keyboard stays at boot. The controls below repeat
the comparisons of the tables:

- `--bios-kbd` keeps the keyboard at boot on those runs and on their `--no-driver` control,
  which attaches it after boot by default too, or `--hotplug-kbd`
  attaches it after boot on any controller (a `--leg` run, with or without `--no-driver`).
- `--no-driver` boots without the DOS driver (the plain legs W1, W3 and W3N only), and `--no-usb-kbd`
  leaves the keyboard out of that control.
- `--ram` and `--smm` select the guest memory and the system management mode
  setting.

The rig's selfcheck covers the options, their refusals and the default attachment
order, and passes at the final commit of the branch that carries it; the guest
readings are the tables above.

## Owed

Task 7.11-R: the Windows 3.0 and 3.1 enhanced mode legs (`enh` kind) on xHCI with the
rig's default (keyboard after boot) and on UHCI with the keyboard at boot as before,
at the final build of the branch that carries task 7.11. Also at that gate, so that any
change in behaviour shows: `--leg W3 --hc xhci --bios-kbd`, recorded as the expected
stop of issue 0020, and the no-driver control with the keyboard attached after boot
(`--leg W3 --no-driver --hc xhci`; `docs/testing/enh-xhci-legs.md` has the legs with the
same system management mode setting). A real-machine reading is owed on a
bench machine: a USB keyboard present at power-on, Windows 3.0 enhanced mode with
RDCUDOS loaded. Windows 3.0 on any real machine remains unread.
