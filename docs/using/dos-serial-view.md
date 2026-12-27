# USB serial ports and rates, RDCUSERP.EXE

`RDCUSERP.EXE` lists the USB COM ports assigned by `RDCUDOS.SYS` and lets
you read or change their configured rates. It needs interface 0.10 or
later in major 0. The commands are unavailable in an enhanced-mode
DOS box while Windows has the USB controllers.

## Running it

1. At the DOS prompt, run `RDCUSERP` to list the assigned ports, including
   empty slots. Each row shows whether a device is present, whether the
   port is open, its BIOS or FOSSIL mode and its configured rate. For a
   connected device, the row also shows its vendor ID, product ID and name.
2. Pick a port by its number (1 through 9) or name (`COM1` through `COM9`).
   Run `RDCUSERP /RATE port bps`. For example, `RDCUSERP /RATE COM2 0`
   shows COM2's configured rate. To set the rate for an attached device,
   use 110, 150, 300, 600, 1200, 2400, 4800, 9600, 19200, 38400, 57600
   or 115200.

| Switch | What it does |
|---|---|
| `/RATE` | Set or query the configured rate |
| `/?` | Show usage |

The program shows the configured rate. A new rate takes effect when the
driver next updates the port. The override stays with the assigned slot
if you unplug and reconnect the device. An application that sets the
line with INT 14h function 00h cancels it, even if the line settings are
the same. Reloading the driver also clears it.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | Help or success, including an empty list |
| 1 | Invalid arguments or a missing or unsupported driver |
| 2 | The driver is busy or away, or the core is unavailable |
| 3 | Unassigned port, missing device when setting a rate, invalid reply or other failed serial call |

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here.

<!-- MANUAL SERIAL.TXT 1 -->
```text
Serial ports
------------

The driver serves up to two USB serial ports through BIOS and FOSSIL
INT 14h calls.

The driver lists its assignments while loading, for example:

  RDCUDOS: USB serial ports as COM2 COM3

/NOSER
  Leaves USB serial ports off. The driver leaves CDC ACM, FTDI, PL2303,
  CP210x and CH34x devices alone and does not hook INT 14h. Interface 0.9
  programs such as RDCUXFER can use unclaimed devices. /NOSER alone does
  not free conventional memory: the serial code and buffers, about 5 KB,
  stay resident unless /WIN is given or interrupts are off (/POLL or
  RdcUsbUseInterrupts=0).

/COM:n
  Starts assigning ports at COM number n (one digit, 1 to 8, default 1),
  skipping numbers in the BIOS serial table. Programs use the ports through INT
  14h. The table stays unchanged, so programs using it cannot find these ports.

/COM1 sends the driver log to COM1 at 3F8h, 115,200 bits per second, 8 data
bits, no parity and 1 stop bit (see SWITCHES.TXT, "The switches of the DOS
driver").

/COMM installs RDCUCOMM.DRV and RDCUCSV.EXE in SYSTEM for Windows 3.x
real and standard mode. It serves PC serial, printer and (3.1
standard, 3.0 real mode) USB serial ports. In 386 enhanced mode Windows
programs get none of these from it; do not use /COMM for a Windows you start
in that mode. DOS programs there can use the USB serial ports, where you
choose the serial ports.


```
<!-- /MANUAL -->
