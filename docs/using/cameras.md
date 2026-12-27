# USB cameras in DOS and in Windows 3.x

The camera programs below are for USB Video Class (UVC) cameras in DOS, Windows 3.0 real and standard mode, and Windows 3.1 standard mode. Cameras also work in 386 enhanced mode (Windows 3.0, 3.1 and Windows for Workgroups 3.11) where you choose the camera part.

In Windows 3.x in 386 enhanced mode a camera has less memory than in DOS or standard mode. Some picture sizes may run at fewer pictures a second there, or be refused.

Some picture sizes may not be offered on USB 1.1 controllers.

## DOS

1. With `RDCUDOS.SYS` loaded and answering requests, run `RDCUTRDO /C`
   to list cameras and their modes. If the driver reports no USB camera,
   the tool displays that result and a successful listing exits with code 0.

When the driver reports no USB camera, `RDCUTRDO /C mode file` with
valid arguments exits with code 3 and writes no capture file. Other
driver errors can give other exit codes.

If the driver serves a camera, the command requests one frame from the
first present camera. The mode list shows the format, dimensions and
maximum frame size in bytes. A mode showing zero bytes is unavailable.
Use `.JPG` for Motion-JPEG or `.BMP` for YUY2 or NV12, which the tool
writes as 24-bit BMP files. Press Ctrl+C or Ctrl+Break to cancel.

If capture starts, the tool waits one BIOS tick at a time for a new
frame, up to 201 waits. If no frame arrives in that time, the command
exits with code 2. When a frame arrives, the tool reads it in pieces
and writes a temporary file beside the destination. It replaces an
existing file after capture succeeds.

The tool attempts to stop a started capture when it ends, including
on cancellation. If the stop fails, it reports the driver status and
the camera may still be streaming. See [The DOS tool](dos-tool.md) for
the exit codes.

## Windows 3.x

`RDCUCAM.EXE` opens the camera window in Windows 3.0 real or standard
mode or Windows 3.1 standard mode. Its capture controls are for a live
picture, 24-bit BMP photos and AVI video.

| Switch | What it does |
|---|---|
| `/MODE n` | Selects mode `n` from the list (0 is the first mode) |
| `/SNAP` | Requests a photo from the first picture |
| `/REC s` | Requests a video of `s` seconds |
| `/QUIT` | Closes the program when the requested work ends or the selected camera is removed. If no camera is available at startup, the window stays open |

In `WIN.INI`, section `[RdcUsbCam]`, the key `RdcUsbCamFolder` sets the folder for photos and videos. The default is `C:\`.

## Setting it up

1. Run the installer from DOS. The camera tools require `RDCUDOS.SYS`.
   If the package contains `RDCUCAM.EXE`, Setup copies it into the
   installation folder. If you choose the camera part, Setup also adds
   `Camera` to the `RDC USB` program group when it creates that group. No
   camera setting is written to `SYSTEM.INI`.
2. [Check the DOS startup configuration](dos-driver-install.md#running-the-installer)
   and make any required edits before restarting into a configuration that
   loads `RDCUDOS.SYS`. Setup adds the driver only to eligible `CONFIG.SYS`
   configurations with XMS. If FreeDOS uses `FDCONFIG.SYS`, add the driver there
   by hand with any switches you want to use.
3. Start Windows in one of the modes listed above.
4. In Windows, open `Camera` from the program group.

The uninstaller removes the program with the other package files by
default. Use `RDCUUNI /K` to keep the installed package files.

## Limits

- The DOS driver hands the controllers to Windows 95, 98 or ME when
  Windows starts and cannot serve cameras while Windows runs.
- Some USB 2.0 cameras may give no picture at any size, most often in
  Windows 3.x 386 enhanced mode, because they need more memory than the
  driver has there. Others may offer pictures no larger than 320 x 240.

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here.

<!-- MANUAL CAMERA.TXT 1 -->
```text
Cameras
-------

In Windows, run RDCUCAM.EXE (Camera in the RDC USB
group) for a live picture, photos and video.

With no camera, RDCUTRDO /C says so and returns 0; /C mode file returns 3
and writes no file.

In DOS:
  1. Run RDCUTRDO /C. A mode showing zero bytes is unavailable.
  2. Run RDCUTRDO /C mode file with a mode number from that list.
     The tool reads the frame in pieces and replaces a file on success.

Ctrl+C or Ctrl+Break cancels capture. The tool tries to stop the camera
even on cancellation. A stop error reports the driver status. The
camera may still be streaming.

Some USB 2.0 cameras may give no picture at any size, most often in
Windows 3.x 386 enhanced mode, because they need more memory than the
driver has there. Others may offer pictures no larger than 320 x 240.


```
<!-- /MANUAL -->
