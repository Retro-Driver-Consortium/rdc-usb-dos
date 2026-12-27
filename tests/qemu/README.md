# QEMU transfer-test fixture

The `usb-xfertest` device model is the vendor-class fixture of the generic
transfer guest readings (roadmap task 1.18-R; design record 0045, section
7.2; the reading record `docs/testing/dos-host-generic-transfers.md`). It
is 46F4:00B6 with bulk IN 81h, bulk OUT 02h and interrupt IN 83h, and
vendor requests that set short reads, NAKs and halts. The head comment of
`hw/usb/dev-xfertest.c` lists them.

The patches are made against QEMU 11.1.2 from the `src/qemu` tree of
[usb4-emu](https://github.com/yeokm1/usb4-emu), QEMU commit
`7a1ff11a2c6bdc4f31e148b3c2d464b53c6550c4`, the base rdc-usb-windows'
`tests/qemu` uses. Obtain a copy of that QEMU tree and commit from the
maintainers. The usb4-emu repository's `docs/TOOLCHAIN.md` describes the
Windows MSYS2 UCRT64 toolchain.

| File | What it is |
|---|---|
| `hw/usb/dev-xfertest.c` | The model, as the patch adds it |
| `patches/0001-usb-xfertest.patch` | Adds the model and its line in `hw/usb/meson.build` |
| `patches/0002-windows-install-tree-copy.patch` | Copies the install tree when Windows refuses a symbolic link (WinError 1314); not needed with Windows Developer Mode on |

QEMU's xHCI model retries a NAKed transfer only on a doorbell or a wakeup
from the device. The model therefore wakes the endpoint concerned 1 ms
after a NAK that will end and after a request that ends a NAK or clears a
halt.

QEMU leaves a usb-uas, usb-bot or usb-uas-storejet added with device_add
detached until its "attached" property is set to true (QEMU
docs/system/devices/usb.rst, "Hotplugging USB storage"). Set it after adding
the SCSI disks for usb-uas and usb-bot. The usb-uas-storejet makes its own
disk from its drive property. Until attached, 'info usb' shows the bridge
at 12 Mb/s and address 0. The usb-uas offers UAS only and cannot attach to
a UHCI or OHCI port because it has no full-speed descriptors.

The usb4-emu QEMU 11.1.2 `rdc-models2` build provides `usb-uas-storejet`.
Its `qemu-system-x86_64.exe` SHA-256 is
`652620d0a2f0043e437c856d1e97dcb1e63007bb495a905894d8b8ef908aaec3`.
The descriptor definitions are in `hw/usb/dev-uas-storejet.c` at
`34ecca99af0c8ed07ebc25ba3259531f47388799` in the QEMU repository.
The model exposes 174Ch:5106h, interface 0, mass storage class 08h
and SCSI subclass 06h at all three speeds.

| Alternate and protocol | Bulk endpoints |
|---|---|
| 0, Bulk-Only (50h) | IN 81h and OUT 02h |
| 1, UAS (62h) | Data IN 81h (usage 03h), data OUT 02h (04h), status IN 83h (02h), and command OUT 04h (01h) |

Full and high speed report bcdUSB 0210h and use 64- and 512-byte
bulk packets respectively. SuperSpeed reports bcdUSB 0300h and uses
1,024-byte bulk packets with endpoint companions. The BOT endpoints
and the UAS data and status endpoints advertise bMaxBurst 15. The
UAS data and status companions advertise MaxStreams 5 (32 streams).
The command companion has bMaxBurst 0 and zero streams.

## Apply and build

In a UCRT64 shell, use absolute paths. Set `RDC_REPO` to this repository,
`QEMU_SRC` to a disposable clean copy of the pinned QEMU source with LF
line endings, and `QEMU_BUILD` to a new build folder outside both trees.
The patches are tracked with CRLF line endings; apply LF copies.

```sh
mkdir -p "$QEMU_BUILD" || exit
for name in 0001-usb-xfertest.patch 0002-windows-install-tree-copy.patch; do
    patch="$QEMU_BUILD/$name"
    python -B -c '
from pathlib import Path
import sys

source, dest = map(Path, sys.argv[1:])
dest.write_bytes(source.read_bytes().replace(b"\r\n", b"\n"))
' "$RDC_REPO/tests/qemu/patches/$name" "$patch" || exit
    (cd "$QEMU_SRC" &&
        git -c core.autocrlf=false apply --check --whitespace=error "$patch" &&
        git -c core.autocrlf=false apply --whitespace=error "$patch") || exit
done
cd "$QEMU_BUILD" || exit
bash "$QEMU_SRC/configure" --target-list=i386-softmmu --disable-docs \
    --disable-werror --enable-slirp --disable-sdl --disable-gtk \
    --disable-whpx --prefix="$PWD/install" || exit
ninja qemu-system-i386.exe || exit
```

Keep the toolchain's UCRT64 runtime DLLs on `PATH` for the executable and
pass it to `tests/dos-host/xferrun.py` with `--qemu`.
