# Generic USB transfers, RDCUXFER.EXE

Setup copies `RDCUXFER.EXE` when it is present in the installation package.

1. Load `RDCUDOS.SYS`, which publishes interface 0.13. `RDCUXFER.EXE`
   needs interface 0.9 or later in major 0. Run
   `RDCUXFER /LIST` to find an available device. Each line gives its
   device id, vendor id (VID) and product id (PID). Use a fresh listing
   after connecting or removing a device. The driver offers unclaimed
   devices, excluding hubs and storage. HID-class devices the HID row
   declines, such as gamepads and vendor HID devices, are not offered
   and cannot be opened.

2. Find the endpoint address in `RDCUTRDO /D id` if the device's
   documentation does not give it. The address includes its direction.
   For example, `81h` is endpoint 1 IN and `01h` is endpoint 1 OUT.
3. Pick one operation. Numbers are decimal, or hexadecimal with a trailing
   `h` or a leading `0x`. A switch may start with `/` or `-`, and its
   letters may be in either case.

   | Operation | What it does |
   |---|---|
   | `/?` | Show this help. |
   | `/LIST` | List devices available for transfers. |
   | `/CTRL id type request value index length` | Send a control request. |
   | `/IN id ep length` | Read from a bulk or interrupt endpoint. |
   | `/OUT id ep file` | Send data from the named file. |
   | `/CLEAR id ep` | Clear an endpoint halt. |
   | `/QUEUE id ep length depth count [/FILE:path]` | Read with queued requests. |
   | `/BENCH id ep length depth count` | Measure a bulk endpoint. |

4. Add `/TIME:ms` to set the transfer or benchmark timeout in milliseconds
   (1 to 60,000). The defaults are 5 seconds for a control, single data or
   queued read request and 30 seconds for a benchmark. The driver grants a
   60-second lease and renews it on valid calls. Omit this option with
   `/CLEAR`, `/LIST` or `/?`.
5. Add `/FILE:path` to name the control OUT input file or the output file
   for control IN, `/IN` or `/QUEUE`. A control OUT data stage requires a
   file of exactly the requested length. The high bit of `type` selects
   control IN. Reads print hexadecimal bytes by default. Control IN and
   `/IN` create a new output file. `/QUEUE` appends each payload to the
   named file in request order. For `/OUT`, give the input file in the
   operation itself. With a zero-length control OUT request, omit the
   option or supply an empty file. The other operations reject `/FILE:path`.
6. Run `RDCUXFER` at the DOS prompt with the operation and arguments you chose.
7. Read the result. Single requests give the number of bytes transferred.
   A short read gives its actual byte count. `/QUEUE` gives each count in
   request order and then the total. `/BENCH` gives completed transfers,
   bytes, milliseconds, peak depth accepted by the controller core and
   bytes per second. An elapsed time of zero gives
   `Elapsed time below clock resolution`. A rate beyond the 32-bit
   display range is shown as 4294967295 bytes/s. On an OUT endpoint the
   benchmark sends zero-filled blocks. BUSY in the benchmark result means
   the controller had no room or bandwidth for more requests.

For example, `RDCUXFER /CTRL 3 80h 6 100h 0 18` reads the device descriptor of
device 3. `RDCUXFER /QUEUE 3 81h 64 4 16` collects 16 reads of up to 64 bytes
each, keeping up to four requests in flight. Depth is 1 to 8 and count is
1 to 65,535 for both queued reads and benchmarks. The driver reports each
device's length limits, up to 4,096 bytes for control or 65,536 bytes for data.
On a UHCI controller one data transfer carries at most 4,096 bytes.
On a UHCI controller a read from an interrupt endpoint transfers at most
one packet per scheduled visit. NAKs and retries can take additional visits.
UHCI runs interrupt reads longer than eight packets in successive parts. A short packet ends the read early.

Press Ctrl+C or Ctrl+Break to stop at the next safe point. The tool gives
the device back on completion, error or cancellation. If CLOSE cannot be
acknowledged, the tool prints the handle's lease and exits with code 2.
Exit code 0 means
success, 1 means usage and 2 means a failure or cancellation. A USB failure
shows the decimal status and detail from the programming interface. See
[the programmer example](dos-usb-transfer-example.md) for a control read
and a loop with several queued tickets.

For a direct interface call, put the request block and every buffer in
conventional memory below the BIOS conventional-memory size. A block or
buffer in a UMB or the HMA returns AX=BADARG with the request block untouched.

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here.

<!-- MANUAL DOS.TXT 5 -->
```text
Generic USB transfers, RDCUXFER.EXE
-----------------------------------

RDCUXFER.EXE sends control, bulk and interrupt transfers to a USB
device that no class driver serves, through interface 0.9 of RDCUDOS.SYS.
The driver offers unclaimed devices, hubs and storage excepted; a HID-class
device the HID row declines, such as a gamepad or a vendor HID device, is
not offered and cannot be opened.

  RDCUXFER /LIST                          the devices available
  RDCUXFER /CTRL id type request value index length
  RDCUXFER /IN id ep length               a bulk or interrupt read
  RDCUXFER /OUT id ep file                send the named file
  RDCUXFER /CLEAR id ep                   clear an endpoint halt
  RDCUXFER /QUEUE id ep length depth count [/FILE:path]
  RDCUXFER /BENCH id ep length depth count

/FILE:path also names the data file of /CTRL and /IN.
Press Ctrl+C to stop.
BUSY in a /BENCH result means the controller had no room or bandwidth for more
requests. /TIME:ms sets the timeout (1 to 60,000 ms; 5 seconds, 30 for /BENCH).
Exit code 0 is success, 1 the usage and 2 a failure or a cancellation.


```
<!-- /MANUAL -->
