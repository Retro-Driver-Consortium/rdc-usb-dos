# Sound in DOS and in Windows 3.x

`RDCUDOS.SYS` and the sound programs below are for USB audio and MIDI devices in DOS and in the Windows 3.x modes listed below. In 386 enhanced mode, Windows for Workgroups 3.11 included, USB sound works where you choose sound and MIDI; Windows 3.0 needs the Multimedia Extensions for wave and MIDI.

`RDCUDOS.SYS` binds supported USB Audio and MIDI functions and provides
playback, recording, MIDI input and output, and mixer controls.

## DOS

The driver reads `RDCUSND.VOL` beside `RDCUCORE.BIN` at startup and keeps the mixer settings as records.

1. At the DOS prompt, run `RDCUATST LOG` after `RDCUDOS.SYS` has loaded.
2. Read the driver's log on screen.

`RDCUATST.EXE` has commands for listing USB audio devices, playing a test tone or PCM wave file, recording a PCM wave file, testing MIDI output, reading MIDI input with optional echo to the synthesizer, and displaying and changing mixer settings.

The tool's PCM ring holds 32,768 bytes of samples in conventional memory.

A program's PCM ring may lie in conventional memory or in an upper memory block that DOS gives the program. The driver refuses a ring that overlaps the EMS page frame.

With an audio device available, `RDCUATST MIX [dev]` restores saved records from `RDCUAUD.VOL` if present and displays the mixer. The form `RDCUATST MIX dev control value` also restores saved records before making a change and saves them to `RDCUAUD.VOL` after a successful change.

Some USB audio devices start muted. RDCUATST MIX dev MUTE 0 unmutes the device and saves the setting to RDCUAUD.VOL; the driver gives it to the device again at its next arrival.

The driver's file uses INI text with one section per device:

```
[RdcUsbMixer.1A2B3C4D]
RdcUsbMixerName=USB Headset
RdcUsbMixerMaster=49152,49152
RdcUsbMixerWave=49152,49152
RdcUsbMixerMute=0
RdcUsbMixerSource=MIC
```

| Key | What it is |
|---|---|
| `RdcUsbMixerName` | The device's name, written for a reader; the driver does not use it |
| `RdcUsbMixerMaster` | The master volume, two decimal numbers 0 to 65535 (left and right) |
| `RdcUsbMixerWave` | The wave volume, in the same form |
| `RdcUsbMixerSynth` | The synthesizer's volume, in the same form |
| `RdcUsbMixerInput` | The recording input's volume, in the same form |
| `RdcUsbMixerCd` | The CD input's volume, in the same form |
| `RdcUsbMixerLine` | The line input's volume, in the same form |
| `RdcUsbMixerMute` | 1 while the device is muted, else 0 |
| `RdcUsbMixerSource` | The recording source: `MIC`, `LINE`, `CD`, `AUX`, `MIX` or `NONE` |

Use an eight-digit hexadecimal device key in the section name. The driver skips unknown keys and clamps numeric values to the allowed range. See [The sound settings file](dos-sound.md) for the file format.

## Windows 3.x

- **Windows 3.0 in real or standard mode:** `RDCUBEEP.DRV` handles `MessageBeep` and can fall back to the PC speaker. It also reads the system sounds named in `WIN.INI` in real mode. The voice interface uses the General MIDI synthesizer when available.
- **Windows 3.0 with the Multimedia Extensions, and Windows 3.1, in standard mode:** `RDCUSND.DRV` is the wave, MIDI and auxiliary driver. It keeps two reserved entries for devices connected after Windows starts. The Multimedia Extensions and this driver require protected mode.
- While Windows runs in 386 enhanced mode, `RDCUMIX.EXE` saves your settings in `SYSTEM.INI`; otherwise it saves them in `RDCUSND.VOL`.

## Setting it up

1. Exit Windows to DOS.
2. Run `RDCUINS.EXE /STD` for Windows 3.0 in real or standard mode, or
   Windows 3.1 in standard mode. If you also start the same installation in
   386 enhanced mode, leave `/STD` off and choose the Sound and MIDI part. Without `/STD`, the installer can still
   request a program group in `WIN.INI` and leaves the sound drivers as they
   are. The mouse for 386 enhanced mode is set up without `/STD`
   ([386 enhanced mode](dos-driver-install.md#386-enhanced-mode)).
3. If the driver files are in the package, Setup copies them into Windows' `SYSTEM` folder and writes the applicable entries below.

4. [Check the DOS startup configuration](dos-driver-install.md#running-the-installer)
   and make any required edits before restarting into a configuration that
   loads `RDCUDOS.SYS`. Setup adds the driver only to eligible `CONFIG.SYS`
   configurations with XMS. If FreeDOS uses `FDCONFIG.SYS`, add the driver there
   by hand with any switches you want to use, only if Setup could not add it.
5. Start Windows with `WIN /S` for standard mode or `WIN /R` for real mode on
   Windows 3.0.
6. Programs that play MIDI through the MIDI Mapper, Media Player among them, need it set up once, because Setup does not do this. With the USB MIDI device connected, open MIDI Mapper in Control Panel, choose Setups, pick a setup or make one with New, and choose Edit. If Windows asks to create MIDIMAP.CFG, or says that a device is not installed, answer Yes. On each channel's line, choose your device in Port Name (RDC and its name; a long name is cut off) and see that Active is marked. Choose OK and answer Yes to save. Leave that setup selected and close the MIDI Mapper with Close (Windows 3.0: OK).

```
[drivers]
wave=rdcusnd.drv
midi=rdcusnd.drv
aux=rdcusnd.drv

[boot]
sound.drv=rdcubeep.drv
```

- Setup writes the `[drivers]` lines only if it copied `RDCUSND.DRV`. It does this on Windows 3.1 and Windows 3.0 with the Multimedia Extensions. On Windows 3.0 without the Extensions, Setup leaves the existing `[drivers]` entries in place.
- Setup writes `sound.drv=rdcubeep.drv` only on Windows 3.0, if it copied `RDCUBEEP.DRV`. Windows 3.1 keeps its own `sound.drv`.
- A `wave=`, `midi=` or `aux=` line that names `WINSOUND.DRV`, and a `sound.drv=` line that names `WINBEEP.DRV`, belong to another program: Setup keeps them and says so.
- Setup saves the old entries in `[RdcUsb]` in `SYSTEM.INI` (`RdcUsbOldWave`, `RdcUsbOldMidi`, `RdcUsbOldAux`, `RdcUsbOldSound`, `RdcUsbOldMouse`, `RdcUsbOldMouseDesc`, and `RdcUsbMadeDrivers` where Setup added the `[drivers]` section). `RDCUUNI.EXE` restores a sound entry only if it still selects the RDC sound driver that Setup put there. It restores the mouse entries only if `mouse.drv` still selects `RDCUMOUS.DRV`. It removes entries that were originally absent and keeps replacement drivers selected after Setup.
- If the package contains `RDCUMIX.EXE`, `RDCUATST.EXE` or `RDCUSND.VOL`, Setup copies them into the installation folder. The uninstaller removes those files with the package by default. Use `RDCUUNI /K` to keep the installed package files.

The DOS driver's [`/RTC` and `/POOL:n` switches](dos-driver-switches.md) control polling and pool size. The normal timer runs about 18 times a second. `/RTC` adds faster polls, within limits that depend on the processor and the clock's rate.

## Limits

- A recording mute is not kept over a restart. The driver switches the
  recording mute off each time the device arrives.
- When you leave Windows, the last fraction of a second of the exit sound can
  be cut off.
- WINAUDIO/AUDIOWIN's Sound Blaster emulation and ISA sound cards are outside this driver's USB sound support. The driver answers the lookup that WINAUDIO/AUDIOWIN, installed separately, makes for WINUSB's driver, so its Sound Blaster emulation can play through a USB Audio device. The answer takes 2,304 bytes, in an upper memory block where one is free. When WINUSB's own driver loads, before or after this driver, WINUSB keeps the answer and this driver logs that it does not give it.
- The DOS driver hands the controllers to Windows 95, 98 or ME when Windows starts and cannot provide sound while Windows runs. See [Windows started from DOS](dos-driver-limits.md#windows-started-from-dos).

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here.

<!-- MANUAL SOUND.TXT 1 -->
```text
Sound
-----

Where USB audio and MIDI devices work is in the table of INSTALL.TXT, "The
systems".

In DOS, run RDCUATST from the installation folder to list the sound
devices; RDCUATST /? shows its commands for playing, recording, MIDI and
the mixer. A change made with RDCUATST MIX is saved in RDCUAUD.VOL.

In Windows, set up the sound drivers with SETUP.EXE or RDCUINS /STD. If
you also start that installation in 386 enhanced mode, leave /STD off and
choose the Sound and MIDI part.
RDCUMIX.EXE sets the volumes and saves them in RDCUSND.VOL, or in
SYSTEM.INI while Windows runs in 386 enhanced mode.

Programs that play MIDI through the MIDI Mapper, Media Player among them,
need it set up once, because Setup does not do this. With the USB MIDI
device connected, open MIDI Mapper in Control Panel, choose Setups, pick a
setup or make one with New, and choose Edit. If Windows asks to create
MIDIMAP.CFG, or says that a device is not installed, answer Yes. On each
channel's line, choose your device in Port Name (RDC and its name; a long
name is cut off) and see that Active is marked. Choose OK and answer Yes to
save. Leave that setup selected and close the MIDI Mapper with Close
(Windows 3.0: OK).


```
<!-- /MANUAL -->
