# The mouse in Windows 1 and 2

Setup leaves Windows 1.0x and 2.x files alone. `RDCUDOS.SYS` provides INT 33h mouse calls for DOS programs. Windows 2.03's own mouse driver receives packets when it registers a handler and enables the BIOS pointing device.

## Choose a mouse in Windows Setup

1. Run Windows Setup.
2. Choose a Microsoft mouse from the list of mice. Use Windows Setup again if you need to change the choice.

## Mouse behavior

- On Windows 2.03, a USB mouse can move the pointer whether it was connected
  at boot or plugged in later. The DOS driver sends packets to the registered
  handler while the BIOS pointing device is enabled. Windows 2.03 is the
  supported Windows 2.x release. DOS programs can still use INT 33h.
  Tablet motion is unavailable through the BIOS packet path.
- On Windows 1.04, with `Microsoft Mouse (Bus or Serial)` selected and only
  a USB mouse connected, Windows draws no pointer, with or without
  `RDCUDOS.SYS`. That mouse driver does not use the BIOS pointing device or
  INT 33h.
- The wheel scrolls through cursor keys. The back and forward buttons type Alt+Left and Alt+Right, at the DOS prompt too. Autoscroll, which the Windows 3.x helper offers (`win3-mouse.md`), is not offered on Windows 1 and 2.
