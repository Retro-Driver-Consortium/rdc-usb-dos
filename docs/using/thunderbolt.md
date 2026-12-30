# Thunderbolt and USB4 docks in DOS

`RDCUDOS.SYS` scans for Thunderbolt and USB4 host interfaces and starts a connection manager for eligible hosts. It can serve USB devices on supported docks without a separate driver. Its log shows the host interfaces it finds and the PCI Express functions it leaves off.

Support for Thunderbolt and USB4 docks is experimental.

## USB devices on a dock

- **The host interface.** The driver serves Intel's Thunderbolt controllers (Falcon, Alpine, Titan and Maple Ridge; Light and Cactus Ridge on Apple machines), Intel's integrated hosts from Ice Lake to Panther Lake, Wildcat Lake, Barlow Ridge (Thunderbolt 5), AMD's USB4 hosts and the USB4 host interface of any vendor, by its PCI class. A USB4 version 2 router is served too. At most four host interfaces are served; a further one is written to the log and left alone.
- **The dock's USB ports.** On a Thunderbolt 3 dock they are the ports of the xHCI controller the dock carries, behind a PCI Express tunnel: the driver starts that controller as it starts any other and serves the devices on it, so a keyboard types, a mouse moves, and a stick or disk gets a letter of the driver's (`dos-driver-limits.md`, "How many controllers and devices"). On a USB4 link the USB3 tunnel comes out as a hub on a port of the computer's own xHCI controller, served as any hub is. A chain of docks is followed, so each dock's ports are served.
- **Devices plugged in later.** A device plugged into a dock while the computer runs is added and served as one plugged into a controller of the computer; one taken out is removed.
- **A dock plugged in before the start.** The driver waits during loading for the dock's tunnels and controllers. Devices found during that wait are available before `CONFIG.SYS` continues. If the wait ends first, the log reports that startup is continuing. Discovery continues after `CONFIG.SYS` moves on, and the dock's devices may become available later.
- **PCI Express hot plug.** When the driver serves a host interface, it watches up to 16 hot-plug-capable PCI Express ports: the port of a dock's tunnel, a PCI Express slot, an ExpressCard slot. A USB controller that appears behind such a port after the start is mapped and started as at loading, and is removed from service when unplugged. A function that is not a USB controller, other than an NVMe drive with `/NVME`, is written to the log and left off (`dos-driver-limits.md`, "A dock behind a Thunderbolt or USB4 port"). A USB controller card, such as an ExpressCard, that you plug in while Windows runs in 386 enhanced mode is not used until Windows ends.

- **The attention button.** A press asks the driver to remove the port's storage devices safely: it flushes their caches, stops them and the controller, and the slot is then powered off. A second press within five seconds cancels the request. Close your files before you press the button. If you use a disk cache, have it write its data first (with SMARTDRV: `SMARTDRV /C`). Only the devices the driver serves are asked. While Windows runs in 386 enhanced mode a press does nothing and the slot stays powered. The driver refuses the request, and the slot stays powered, when a cache cannot be flushed, a write or a flush failed earlier, a disk refuses to be stopped, or DOS uses the disk through the BIOS. The indicator then stops blinking and the log gives the reason; the disks stay in service, or, where one had been stopped already, its controller is started again. A later press asks again; an earlier failed write or flush refuses one press only, and the data it lost is not recovered by pressing again. Where a function on the card left or could not be read during a press, the button no longer powers that card off: take it out, or restart the computer first. `/PCIHP` watches these ports even on a computer where no host interface is found.

  To see on the screen whether each device is safe to remove, eject it first:

  1. Close open files on the port's storage devices.
  2. Run `RDCUTRDO /E d:` for each storage device on the port, replacing
     `d:` with a drive letter the DOS driver assigned to that device.
     You can also use `RDCUTRDO /E id` with the decimal device ID from
     the [USB tree](dos-tool.md).

  3. Press the button only after each device is reported safe to remove.

## The two connection managers

The host interface's firmware runs a connection manager on some computers and none on others. The driver runs its own connection manager on supported hosts with no firmware manager or with the firmware manager disabled.

- **The firmware's connection manager** (Intel's, the ICM). On Intel hosts with a supported firmware manager, the driver tells the firmware that it is ready and approves eligible devices as they connect. The firmware builds the PCI Express tunnels, and the driver starts supported USB controllers behind them.
- **The driver's own connection manager.** On USB4 hosts with no firmware connection manager (Intel's from Lunar Lake, Barlow Ridge, AMD's and ASMedia's hosts, and any host interface of the USB4 class), on Tiger Lake-class and Maple Ridge hosts whose firmware connection manager is turned off, and on Thunderbolt 1 to 3 hosts of Apple machines, the driver finds the routers, builds the PCI Express tunnels (and the USB3 tunnels on USB4 links) and follows daisy chains. A tunnel the firmware built before the driver started is kept, not reset.
- **ASMedia ASM4242.** Before starting the connection manager, the driver attempts the USB4 handover using the firmware's ACPI tables. As a fallback, it checks the board against supported profiles only if the driver found a PCI Express configuration window (ECAM) and the ACPI result indicates an unrecognized firmware layout. A handover denied by the firmware does not qualify. If neither route can perform the handover, the log gives the reason and the dock may be unavailable.

## The firmware settings a dock needs

These are the computer's setup program's settings. Which ones exist, and their names, differ from one computer to another.

1. **Enable Thunderbolt or USB4 support.** Look for a setting called "Thunderbolt" or "USB4".
2. **Select "No Security" or "User Authorization".** The driver does not serve "Secure Connect": it needs a key, and the driver keeps none. A device the firmware would approve only under Secure Connect may not be approved.
3. **Enable PCI Express resource reservation if offered.** It may be called "Thunderbolt PCIe reservation", "PCIe hot-plug resource reservation" or "reserve PCIe bus and memory". A device behind a tunnel needs usable bus numbers and a memory window. The driver leaves the device off if it cannot allocate those resources.
4. **Choose firmware or software mode if offered.** The driver can use either mode on hosts that support it. Check the log to see which connection manager runs.

## The switches

The driver logs the switches given at loading. By default it starts eligible host interfaces, enables both tunnel settings and watches PCI Express hot-plug ports when it serves a host interface. See [DOS driver switches](dos-driver-switches.md).

| Switch | What it does |
|---|---|
| `/NOTB` | Leaves Thunderbolt and USB4 host interfaces without a connection manager handle. With `/PCIHP`, the driver still watches eligible PCI Express hot-plug ports |
| `/NOTBPCIE` | Prevents the driver's connection manager from creating new PCI Express tunnels. USB3 tunnelling remains available. A firmware connection manager can still create PCI Express tunnels |
| `/NOTBUSB` | Prevents the driver's connection manager from creating USB3 tunnels. PCI Express tunnelling remains available, including for a Thunderbolt 3 dock's xHCI controller |
| `/PCIHP` | Watches up to 16 hot-plug-capable PCI Express ports even if the driver serves no Thunderbolt or USB4 host. An xHCI, EHCI or OHCI controller plugged into a watched port can be started after loading |

## What is not served

- **An NVMe drive behind a PCI Express tunnel that the BIOS may be using,** or that shares a port with a USB controller the driver starts, or whose tunnel the driver's connection manager did not set up or find (a tunnel of the computer's own firmware connection manager, say), or any NVMe drive without `/NVME`: it is written to the log and left alone. With `/NVME`, other NVMe drives behind a tunnel get DOS drive letters as USB disks do. With `/NVME`, a press of the attention button also writes out the drive's cache and stops it. Where the drive cannot be stopped safely, the press is refused and the slot stays powered.
- **A UHCI controller behind a tunnel.** Its registers are an I/O window, which the driver does not open; it is written to the log and not started.
- **Any other function behind a tunnel.** A function that is not a USB controller (an Ethernet adapter, say) is written to the log with its class and left off.
- **A controller behind a tunnel whose register window cannot be mapped,** because the window lies above 4 GB or the driver's window has no room: it is written to the log and not started.
- **A host interface whose registers are above 4 GB:** written to the log and left alone, as a USB controller is.
- **A monitor on the dock.** DisplayPort output is not served: the driver's own connection manager does not build a DisplayPort tunnel, and one the firmware built before the driver started is left as it is.
- **A link between two computers (host-to-host), NVM upgrades and Secure Connect.**
- **Windows 95, 98 and ME.** No dock devices are served there. When Windows 95, 98 or ME starts, the driver stops its connection managers and leaves the host interface to Windows; the tunnels it built stay up. The DOS driver brings the dock back into service when it restarts USB service. With `/WIN`, USB stays off in DOS (`dos-driver-limits.md`, "A dock behind a Thunderbolt or USB4 port").

## A dock in Windows 3.1 and 3.11 386 enhanced mode

The USB devices on a dock work, and with `/NVME` its NVMe drives.

- Connect the dock before Windows starts. One plugged in, or plugged in again, while Windows runs waits until Windows ends.
- An NVMe drive that is unplugged is gone until Windows ends.
- The enhanced mode driver must be loaded (not `/NOVXD`) with enough memory; otherwise the dock is left out.
- At most eight USB controllers, the computer's own included, work in Windows.
- An NVMe drive works there only where DOS served it before Windows started.

## If a dock is not served

1. Check the firmware settings above.
2. Check the driver's log for the host interface, the connection manager and the reasons for leaving functions off. Use `/S` to show the log on the text screen during loading, or `/COM1` to send it to a serial port. See [DOS driver switches](dos-driver-switches.md).
3. Run `RDCUTRDO /B` to see each host interface and its connection manager, and any routers, adapters, tunnels or devices reported by that manager. In the [USB Tree for Windows 3.x](usb-tree.md), open "The driver and its controllers" for the same information. See the [DOS tool guide](dos-tool.md) for more about the command.

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here.

<!-- MANUAL DOCKS.TXT 1 -->
```text
Thunderbolt and USB4 docks
--------------------------

The DOS driver serves USB devices on supported Thunderbolt and USB4 docks
without a separate driver, also on a chain of docks and when they are
plugged in later.

The computer's firmware settings (their names differ):

  1. Enable Thunderbolt or USB4 support.
  2. Select "No Security" or "User Authorization", not "Secure Connect".
  3. Enable PCI Express resource reservation if it is offered.

Not served: a monitor, an NVMe drive without /NVME, or another function of
a dock that is neither a USB controller nor an NVMe drive.

In Windows 3.1 and 3.11 386 enhanced mode, connect the dock before Windows
starts. No dock devices are served while Windows 95, 98 or ME runs.

The switches /NOTB, /NOTBPCIE, /NOTBUSB and /PCIHP are in SETTINGS.TXT.

If a dock is not served, check the firmware settings, read the log (/S or
/COM1) and run RDCUTRDO /B.
```
<!-- /MANUAL -->
