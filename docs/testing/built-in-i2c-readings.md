# The built-in driver's I2C part: emulator readings

Single runs of an unfinished slice (design record 0058, slice S3). No real PC
was read.

- Builds: `RDCULAP.SYS`, `RDCULAP.BIN` and `RDCULAPI.MOD` at commit 0a1756639
  (the loader of 8604bde8f, before the changes of the later loader branch), the
  platform pair at its pin in `src/dos/platform.commit`. Beside the USB
  driver: `RDCUDOS.SYS` 0.1.0.0.
- Machine: QEMU `pc` under TCG, 32 MB, a modelled DesignWare I2C controller
  with one HID over I2C precision pad named by an ACPI table. The finger is
  moved four times; `MKTST.COM` counts the events the mouse driver reports.
- `CTMOUSE.EXE` is loaded after the drivers.

| Row | Events |
|---|---|
| MS-DOS 6.22, the built-in driver alone | 74 |
| the same, loaded high with `EMM386` | 74 |
| FreeDOS 1.4 | 74 |
| a restart by Ctrl+Alt+Del, then again | 74, 74 |
| `-cpu 486` (this emulator runs `RDTSC` on it) | 75 |
| no pad on the bus, the table naming one | 0, the start goes on |
| a pad that never answers its descriptor | 0, the start goes on |
| `RDCUDOS.SYS` loaded after, MS-DOS 6.22 | 0 |
| the same, without `CTMOUSE.EXE` | 0 |
| the same, FreeDOS 1.4 | 0 |
| the same, after a restart | 0, 0 |
| `RDCUDOS.SYS` after, loaded high with `EMM386` | 74 |

Beside `RDCUDOS.SYS` the pad is read (the model counts its reports) and INT
15h belongs to the USB driver, which answers the BIOS pointing device calls
itself. The hand-over between the two drivers (slice S2) is not built. Why the
row loaded high differs was not found.

Not read: a pad that stops answering after it has worked (the model cannot be
told to), a 386, a PC without a time stamp counter, Windows.
