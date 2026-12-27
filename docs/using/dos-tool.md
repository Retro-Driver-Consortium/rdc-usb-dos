# The DOS tool, RDCUTRDO.EXE

`RDCUTRDO.EXE` is a 16-bit real-mode DOS program. It shows the state of
`RDCUDOS.SYS`, the USB controllers and devices it found, the disks and
their drive letters and partitions, and the driver's log. It uses the
same switches as WINUSB 1.2's `WININFO.EXE` for corresponding views
(WINUSB commit `931b07f`).

It also asks DOS and the disk cache to write buffered data, then asks
the driver to flush and stop a USB storage device for safe removal.

It prints line by line to standard output and keeps no screen of its own: no colour, no keys, the same output in every text mode. Its output can be redirected to a file for a fault report (`RDCUTRDO /L > LOG.TXT`) or paged with `MORE`.

For a full-screen view with the keys, the USB Tree `RDCUTRFS.EXE` shows the tree, device details and log. It also saves a report and asks for confirmation before stopping a storage device (`usb-tree.md`, "At the DOS prompt, full screen").

## What it needs

Load `RDCUDOS.SYS` from `CONFIG.SYS`, or from `FDCONFIG.SYS` if FreeDOS uses it.
See the [DOS driver installation instructions](dos-driver-install.md).
`RDCUTRDO.EXE` uses the driver's INT 2Fh interface. It reports when the
driver is missing, when another program has put back INT 2Fh, or when the
driver's interface major version differs from the tool's.

The Thunderbolt and USB4 view (`/B`) needs interface 0.7 or later. With an
earlier driver the tool reports that the driver has no such view.

The tool can report `WINUSB is loaded.` Setup requires WINUSB to be removed before installing this driver.

## Running it

1. For a specific view or action, choose a switch from the table below.
   A switch may start with `/` or `-`.
2. Run `RDCUTRDO` at the DOS prompt. Add the switch and any arguments,
   or run it on its own for status.

   ```
   RDCUTRDO [/T] [/D id] [/E id | /E d:] [/L] [/X] [/P] [/U] [/H] [/I] [/B] [/C [mode file]] [/?]
   ```

   Every run starts with a banner line. The program acts on the first switch, or shows status if you omit it.

| Switch | What it shows |
|---|---|
| none | The status: the driver's version and build, the interface's version, the version of the host contract of rdc-usb-core, the commits of rdc-usb-core and rdc-usb-function-drivers it was built from, the state in words, the switches the driver was given, the counts of controllers, devices, disks and drive letters, the free memory of the driver's pool and the time since it started; then the controllers, the disks, the drive letters and the USB tree with only the ports in use; and, where the driver serves a Thunderbolt or USB4 host interface, the view of `/B` without the lanes that are not up |
| `/T` | The USB tree with every port, empty ones too |
| `/D id` | The descriptors of USB device `id`, the number in brackets in the tree: the device descriptor, each configuration with its interfaces, endpoints and class descriptors, field by field, each with its bytes, and the BOS descriptor where the driver read one. A descriptor that is cut short or malformed is shown as far as it goes, with its remaining bytes |
| `/E id` | Safe removal of the USB storage device `id` |
| `/E d:` | Safe removal of the device that holds drive `d:` |
| `/L` | The driver's log: the lines the driver has kept since it started (a ring of 16 KB that drops the oldest lines when full. It includes the startup lines of the driver's image, `RDCUCORE.BIN`, but not the messages the 16-bit part of `RDCUDOS.SYS` prints itself) |
| `/X` | The driver's log as its export: every line kept, from the oldest, numbered by where it stands in the log, with the lines given up before them counted, and the log's counts: the size of the ring, the lines it has taken since the driver started, the lines refused (too long, the log busy, before the ring was there), the lines given up and the times it was cleared |
| `/P` | The partitions and file systems of every disk: for an MBR or GPT disk each partition with its start, size, type, drive letter and, for FAT, its clusters and label; the logical drives of an extended partition; exFAT and NTFS volumes are named |
| `/U` | The drive letters only: each letter, whether it is fixed or a reserved slot, and its disk, partition, start, size, type and label |
| `/H` | Every USB controller found on PCI, by type, with its place on the bus, interrupt line (`polled` where it has none), ports, register address, and whether it is served by this driver or left (by a switch, to the BIOS, above 4 GB, kept off, failed), with the switch reason in brackets (`/NOHC`, `not named by /HC`, `/NOMSC, the BIOS's USB disk`, `/NOUHCI` to `/NOXHCI`); and the BIOS disks this driver serves, with the DOS drives mounted from each where DOS tells it |
| `/I` | The USB keyboards, mice and tablets with their ids, the pointer speed, the state of the lock keys, who takes the wheel and how the pointer is read |
| `/B` | Thunderbolt and USB4 (`thunderbolt.md`): each host interface the driver serves, with its place on the bus and which connection manager runs on it (the driver's own, or the firmware's with its security level); under the driver's connection manager each router with its route, its adapters (a lane with its state: up, training, disabled, unplugged; another adapter `in use` where a tunnel uses it) and each PCI Express, USB3 or DisplayPort tunnel with its two adapters, `(set up by the firmware)` where it was found built at the start; under the firmware's, each device it reports and its authorization status. A value the driver does not know is shown as `?`. Where the connection manager is busy the host interface is shown alone, with `ask again`; a driver built without the connection manager's view shows each host interface alone, with `not in this driver` |
| `/C` | Lists USB cameras and their modes if the driver serves them |
| `/C mode file` | Requests a frame in the given mode and saves it to the named file if capture succeeds |
| `/?` | The usage text |

`/LU` of WINUSB's tool is not carried.

### USB cameras

`/C` needs driver interface 0.6 or later. With no camera, both forms
report `No USB camera is present.`: `/C` exits with code 0 and
`/C mode file` exits with code 3 without saving a file. Malformed capture
arguments give code 1. An older driver can refuse the camera call as
unsupported, giving code 3.

With a camera, the mode list shows each mode's format,
width and height in pixels, and maximum frame size in bytes. A mode with a
maximum of zero is unavailable. Capture saves Motion-JPEG as a JPG file
and YUY2 or NV12 as a 24-bit BMP file. If capture starts but no frame
arrives within the wait, the tool returns code 2. See the
[USB camera guide](cameras.md) for capture details.

### Removing a storage device

1. Close files on the device's drives.
2. Run `RDCUTRDO /E` with a drive letter or the decimal device ID from the USB tree.
   For example, use `RDCUTRDO /E E:` for drive E: or `RDCUTRDO /E 5` for
   device 5.
3. Wait for the message that the device can be removed safely, then unplug it.
   The tree marks it `[safe to remove]` and its drive letter is empty.

The tool asks DOS to write its buffers (INT 21h function `0Dh`), then asks a
disk cache such as SMARTDRV to write what it holds (INT 2Fh function `4A10h`).
It then asks the driver to flush the device's write cache and stop the device.

The tool refuses to stop:

- a device that is not USB storage (`Device 1 is not a storage device.`);
- a device that holds the drive DOS started from, or that might hold it.
  If DOS cannot identify its startup drive, or the tool needs the BIOS disk
  map and cannot read it, removal is refused. If the map lists BIOS disks
  without their DOS drive letters, devices on that list are refused;
- a device that holds a BIOS disk served by the driver;
- in 386 enhanced mode, a device with a file open on one of its drives, a
  device that holds Windows or the swap file, a moment when DOS is busy, and
  a case where open files cannot be told
  ([The USB Tree](usb-tree.md), "In 386 enhanced mode");
- a drive letter that is not this driver's (`Z: is not a drive of this driver.`).

If removal is refused, the device stays running. The `Flush failed` message
can mean a cache flush failed or a unit failed to stop. A failed flush
can leave unwritten data. The driver flushes all units before stopping
any. If a unit fails to stop, earlier units may already be stopped.
Leave the device connected and run `/E` again. If the drive letter you
used has disappeared, retry with the device's decimal ID from the USB tree.

### Exit codes

| Code | Meaning |
|---|---|
| 0 | Done |
| 1 | The usage, not enough memory, the driver not found, an incompatible interface major version, or an unsupported switch |
| 2 | Windows has the controllers, the driver stands aside, its image failed to start, it is busy, or a started camera capture timed out waiting for a frame |
| 3 | The device or drive asked for is not there, is not storage, or a unit failed to flush or stop; with `/B`, no Thunderbolt or USB4 host interface is served, or the driver has no such view; also returned for a camera capture request with no camera served |
| 4 | A removal refused |

During the initial disk and drive-letter lookup for `/E`, Windows owning
the controllers or the driver standing aside gives code 2. Other lookup
failures, including a busy driver or an image that failed to start, give
code 3. A batch file can test `ERRORLEVEL` after `/E`.

## In Windows

Under Windows 3.x and Windows 95 the program runs in a DOS box or a DOS session. When the DOS driver hands off the controllers to Windows, the tool reports
that state and exits with code 2 when you request a view.

## Examples

The examples show the form of the output. Device names, numbers and addresses may differ on your system.

`RDCUTRDO /U`:

```
Drive letters (first D:)
  D:  fixed  disk0 part 1  start 63  31 MB  type 06  "STICK      "
  E:  slot   empty
  F:  slot   disk1 part 0  start 2048  200 MB  type 0C  "NO NAME    " read-only
```

`RDCUTRDO /H`:

```
USB controllers on PCI
  UHCI 8086:7020 at 00:03.0, IRQ 9, 2 ports, served
       registers FEBF0000
  OHCI 8086:7021 at 01:03.1, IRQ 10, left by a switch (/NOOHCI)
       registers FEBF1000, companion of controller 3
BIOS disks this driver serves
  81h  disk0, 31 MB, DOS drives D: E:
```

`RDCUTRDO /I`:

```
USB input devices: 1 keyboard(s), 2 pointing device(s)
  [  1] keyboard
  [  4] mouse
  [  7] keyboard tablet
  Pointer speed:  150 percent
  Lock keys:      Scroll Lock off, Num Lock on, Caps Lock off
  Wheel:          taken by a program (INT 33h or the wheel helper)
  Pointer read by: the INT 33h provider
```

`RDCUTRDO /P`:

```
Partition table: MBR, disk signature 12345678
  1     FAT12, 3961 clusters of 512 bytes
       label "FLOPPY"
       1 MB, start 63
       type 01 FAT12, active
  2  D: FAT16, 24941 clusters of 2 KB
       label "SIXTEEN"
       48 MB, start 4096
       type 06 FAT16
```

`RDCUTRDO /B`, a USB4 host with a dock behind it:

```
Thunderbolt / USB4
  Tiger Lake, 8086:9a1b at 00:0d.2, host interface version ?
  the driver's connection manager
  router route 0000000000000000: USB4, 12 adapters
    adapter  1: lane      up
    adapter  3: lane      disabled
    adapter  9: PCIe down in use
    Acme Dock 4 route 0000000000000001: USB4, 10 adapters
  PCIe tunnel to route 0000000000000001: adapter 9 of the host -> adapter 9
```

`RDCUTRDO /D 1`, the start of a keyboard's descriptors:

```
Device descriptor
  bcdUSB               1.10
  bDeviceClass         0x00 (defined per interface)
  bDeviceSubClass      0x00
  bDeviceProtocol      0x00
  bMaxPacketSize0      8
  idVendor             0x0627
  idProduct            0x0001
  bNumConfigurations   1
  0000: 12 01 10 01 00 00 00 08 27 06 01 00 00 00 01 02
  0010: 03 01
```

`RDCUTRDO /E 3`, a stick removed:

```
Device 3 can be removed safely.
```

The tree after it shows the device as `[safe to remove]`.

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here.

<!-- MANUAL DOS.TXT 4 -->
```text
The DOS tool, RDCUTRDO.EXE
--------------------------

RDCUTRDO.EXE shows driver status, USB controllers and devices, disks,
partitions, drive letters and the log. It asks DOS and the disk cache
to flush before asking the driver to stop USB storage for removal.
This 16-bit real-mode tool uses WINUSB WININFO.EXE's view switches.

It prints plain text to standard output in every text mode and takes no
keystrokes. Use RDCUTRDO /L > LOG.TXT to save a log for a fault report,
or pipe the output to MORE.

What it needs

RDCUDOS.SYS must be loaded. The tool checks for interface major version 0
on INT 2Fh. It reports an absent driver or one whose interface no longer
answers after another program restores INT 2Fh. The Thunderbolt and USB4
view (/B) needs version 0.7. The tool reports when the view is unavailable.

Running it

  1. Run RDCUTRDO for status, or use a switch:

     RDCUTRDO [/T] [/D id] [/E id | /E d:] [/L] [/X] [/P] [/U] [/H] [/I] [/B]
              [/C [mode file]] [/?]

  2. Read the output.

A switch starts with "/" or "-". Only the first switch is acted on.

No switch
  Driver, interface and host contract versions, build and source commits,
  state, switches, counts of controllers, devices, disks and drive letters,
  free pool memory and uptime. Then the controllers, disks, drive letters
  and USB tree (ports in use only), plus /B where available (active lanes
  only).

/T
  The USB tree with every port, empty ones too.

/D id
  The descriptors of USB device id, the number in brackets in the tree: the
  device descriptor, each configuration with its interfaces, endpoints and
  class descriptors, field by field, each with its bytes, and the BOS
  descriptor where the driver read one. A descriptor that is cut short or
  malformed is shown as far as it goes, with its remaining bytes.

/E id
  Safe removal of the USB storage device id.

/E d:
  Safe removal of the device that holds drive d:.

/L
  The 16 KB log ring includes startup lines from the driver image.
  The oldest lines are dropped as it fills. Messages the 16-bit
  part of RDCUDOS.SYS prints itself are outside the ring.

/X
  The driver's log as its export: the lines kept, from the oldest,
  and the log's counts.

/P
  The partitions and file systems of every disk: for an MBR or GPT disk
  each partition with its start, size, type, drive letter and, for FAT, its
  clusters and label; the logical drives of an extended partition; exFAT
  and NTFS volumes are named.

/U
  The drive letters only: each letter, whether it is fixed or a reserved
  slot, and its disk, partition, start, size, type and label.

/H
  Every USB controller found on PCI, by type, with its place on the bus,
  interrupt line (polled where it has none), ports, register address, and
  whether it is served by this driver or left (by a switch, to the BIOS,
  above 4 GB, kept off, failed), with the switch reason in brackets
  (/NOHC, not named by /HC, /NOMSC, the BIOS's USB disk, /NOUHCI
  to /NOXHCI); and the BIOS disks this driver serves, with the DOS drives
  mounted from each where DOS tells it.

/I
  The USB keyboards, mice and tablets with their ids, the pointer speed,
  the state of the lock keys, who takes the wheel and how the pointer is
  read.

/B
  Thunderbolt and USB4: each host interface the driver serves, with its
  place on the bus and which connection manager runs on it (the driver's
  own, or the firmware's with its security level); under the driver's
  connection manager each router with its route, its adapters (a lane with
  its state: up, training, disabled, unplugged; another adapter "in use"
  where a tunnel uses it) and each PCI Express, USB3 or DisplayPort tunnel
  with its two adapters, "(set up by the firmware)" where it was found
  built at the start; under the firmware's, each device it reports and
  whether it is approved. A value the driver does not know is shown as "?".
  Where the connection manager is busy the host interface is shown alone,
  with "ask again"; a driver built without the connection manager's view
  shows each host interface alone, with "not in this driver".

/C [mode file]
  Lists the cameras and their modes, or saves a frame (see CAMERA.TXT,
  "Cameras").

/?
  The usage text.

/LU of WINUSB's tool is not carried.

Safe removal

  1. Close all files on the device's drives.
  2. Run RDCUTRDO /E with its drive letter or decimal USB device ID.
  3. Wait for "Device n can be removed safely." before unplugging.

Use a USB storage device and, if using a letter, a drive of this driver.
The tool refuses the boot device, or refuses if DOS cannot name its
boot drive or a needed BIOS disk map cannot be read. If that map lacks
DOS drive letters, the tool refuses devices listed in it. The driver
refuses any device with a BIOS disk it serves. A flush failure can leave
data unwritten. A later stop failure can leave part of the device
stopped. Leave it connected and retry /E. Use its decimal ID if the letter
is gone.

Exit codes

  0   Done.
  1   Usage, not enough memory, driver not found, incompatible interface
      major version, or unsupported switch.
  2   Windows has the controllers, the driver stands aside, its image
      failed to start, or the driver is busy. A camera capture timeout
      also returns 2 if capture is available.
  3   Device or drive absent, device not storage, flush or stop failed,
      capture without a camera, or /B without a USB4 or Thunderbolt
      interface or view.
  4   A removal refused.

During /E's initial disk and unit lookup, code 2 means Windows has the
controllers or the driver stands aside. Other lookup failures return 3.
Batch files can test ERRORLEVEL after /E.


```
<!-- /MANUAL -->
