# Sound in Windows 3.x (386 enhanced mode), readings with Media Player

Emulator only, one run each.

- Media Player playback in mid-session on kit df5-rc1: Windows 3.1 and Windows
  for Workgroups 3.11, UHCI and xHCI: the whole 4 s file reaches the device
  (176400 of 176400 frames), unmuted, once in the device's recording. The same
  with WINUSB's driver. Not run on Windows 3.0.
- Earlier play rows without a variant never played the file and prove nothing
  about Media Player.
- Windows' exit sound loses its last 27 to 66 ms with our driver (with WINUSB's
  it is whole): listed for the next version.

The rig is on branch `wt/dos-avrig` (commit `9a2bccea`), test scripts only.
