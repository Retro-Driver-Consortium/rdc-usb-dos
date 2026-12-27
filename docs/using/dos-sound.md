# The sound settings file, RDCUSND.VOL

`RDCUDOS.SYS` reads the mixer settings of USB sound devices from `RDCUSND.VOL`, in the folder `RDCUCORE.BIN` is loaded from (the driver's own folder), each time it loads. It keeps the settings as records and applies the matching record to a USB sound device when the device arrives.

The file is INI text with a section for each device. The section uses an eight-digit hexadecimal key, computed by seeding WINUSB's CRC-32 with the device's vendor and product IDs and hashing its name.

- Blank lines and lines beginning with `;` or `#` are ignored. Put each value after its `=`. Spaces around names and values are ignored, and key names are case-insensitive.
- The driver keeps settings even for devices it has not seen. It keeps up to sixteen records and replaces the oldest when a seventeenth is read.
- The driver reads up to 8 KB. Numeric values outside their range are clamped. The driver logs and skips lines it cannot read.

```text
[RdcUsbMixer.00112233]
RdcUsbMixerName=USB headset
RdcUsbMixerMaster=65535,65535
RdcUsbMixerWave=32768,32768
RdcUsbMixerMute=0
RdcUsbMixerSource=MIC
```

In `RDCUSND.VOL`, a section for each device, `[RdcUsbMixer.XXXXXXXX]`, with these keys:

| Key | Default | What it does |
|---|---|---|
| `RdcUsbMixerName` | (none) | The device's name, written for a reader; the driver does not use it |
| `RdcUsbMixerMaster` | 0 | The master volume: the left and the right channel, 0 to 65535, separated by a comma; one number sets both |
| `RdcUsbMixerWave` | 0 | The wave volume, written as the master's |
| `RdcUsbMixerSynth` | 0 | The synthesizer's volume, written as the master's |
| `RdcUsbMixerInput` | 0 | The recording input's volume, written as the master's |
| `RdcUsbMixerCd` | 0 | The CD input's volume, written as the master's |
| `RdcUsbMixerLine` | 0 | The line input's volume, written as the master's |
| `RdcUsbMixerMute` | 0 | 1 mutes the device |
| `RdcUsbMixerSource` | NONE | The recording source: `MIC`, `LINE`, `CD`, `AUX`, `MIX` or `NONE` |

While Windows runs in 386 enhanced mode, `RDCUMIX.EXE` saves your changes in `SYSTEM.INI`, section `[rdcusnd.drv]`, and `RDCUSND.DRV` sets them again when it finds that device.

Otherwise `RDCUMIX.EXE` saves the changes you make to `RDCUSND.VOL`. `RDCUATST MIX` keeps its own file, `RDCUAUD.VOL`, in the same folder. See [Sound in DOS and in Windows 3.x](sound.md).

## Reading the driver log

1. At the DOS prompt, run `RDCUATST LOG` after `RDCUDOS.SYS` has loaded.
2. Read the log for messages about any settings the driver skipped.
