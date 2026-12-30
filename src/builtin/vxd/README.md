# src/builtin/vxd: the enhanced mode VxD for built-in devices

`RDCULAP.386`, by design record 0060: the built-in PS/2 touch pad and HID over I2C devices in Windows 3.x 386 enhanced mode, one image for Windows 3.0 and 3.1x. `RDCULAP.SYS` offers it at INT 2Fh `1605h` where there is a device for it. Built by `scripts/build-builtin-386.py`.

| File | Holds |
|---|---|
| `rdculave.asm` | the DDB, the control entry, the thunks into C, the wrappers of the services called |
| `rdculavh.c` | who has the pad's port, taking it and giving it back, the watch, the way of a report to `RDCUMOUS.DRV`, the start and the end |
| `rdculavd.c` | the pad in a DOS session: a BIOS handler's packets, or the mouse block of `RDCUDOS.SYS` |
| `rdculavt.c` | the clock for short waits: the timer chip, read only |
| `rdculavp.c` | stands in for the pad families this image leaves to Windows |
| `rdculavi.c` | the I2C client: `PLAT.386`'s bus interface, its owners' notices, and what the device code asks of its module |
| `rdculavy.c` | a keyboard on I2C: its keys to VKD, the lock lights |
| `rdculavl.h` | included before every C file: no log, and `kbc.c`'s ports |
| `rdculav.h` | the interfaces between them, with `RDCULAP.SYS`'s block and with `RDCUMOUS.DRV` |

The device code (`ptp.c`, `ps2.c`, `kbc.c`, `ps2tp.c`, `synaptics.c`, `i2c.c` and what they call) comes from the pinned checkout of rdc-winhid. The host tests are `tests/builtin/lapvxd.py`, the guest rows `tests/builtin-dos/guest/enh.py`.
