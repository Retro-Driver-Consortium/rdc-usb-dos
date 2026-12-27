# Phase 7 transfer readings

The transfer reads on two DOS bases. MS-DOS 6.22 completes it for all three
Windows pairings. On FreeDOS 1.4 Windows enhanced mode does not start, so its
readings stop at the DOS-side stop and the SIS return.

## MS-DOS 6.22

The `slice1c` kit was built from DOS branch `wt/p7x-transfer` at
`a668647d`, with rdc-usb-core pinned at `a4db21a3` (tree `6f5d0f7e`)
and rdc-usb-function-drivers at `d729143d` (tree `2c3f0251`).
All 118 staged kit files had matching SHA-256 hashes on the staging PC
and another test computer. The kit's `PROVENANCE.txt` lists the hashes, including these
driver files.

| Kit file | SHA-256 |
|---|---|
| `drv/RDCUDOS.SYS` | `7ae00cecf92ad1078ba67f7317c4a0df4790c0fe17de7c4331f47f5674ea40c7` |
| `drv/RDCUCORE.BIN` | `b128644430f7e3325134064bc24bfd8bc19d660ed8a816d80d8b732b37622b90` |
| `vxd/RDCUENH.386` | `8a998fc5051bd25a6d5dbcdc51b4cae40d70120ea46eeae30b95806293843b2e` |
| `vxd/RDCUW30.386` | `7d4ae451df4213d1bae9e6091a9cbac50617731eb35a3c785e8acbfee78d24e6` |

Each Windows base ran in 386 enhanced mode on UHCI and OHCI, each at 8
and 16 MB. These were 12 emulator readings, each single. The guest queue
on that computer ran the following jobs. Each job exited 0, all 196 checks per job
were true, and all four configurations per job reported `TRANSFER` exit 0.

| Windows base | Guest job | Offer on both starts |
|---|---|---|
| Windows 3.0 | `p7-slice1c-msdos622-w30` | Declined |
| Windows 3.1 | `p7-slice1c-msdos622-w31` | Prepared |
| Windows for Workgroups 3.11 | `p7-slice1c-msdos622-wfw311` | Prepared |

Each reading covered two Windows starts and exits. The `1606h` trace
showed generation 1 on the first exit and generation 2 on the second.
On both starts the aligned XMS range lay inside the DOS lock, and the
trace confirmed DMA publication after the RDHO record. On both exits
the same XMS handle was freed before the DOS controller restarted.
The trace checks found zero controller register writes inside either
hand-over window and recorded writes before, between and after the two
windows.

These readings cover the HIMEM no-hardware diagnostic transfer.
Live polling and admission qualification remain open.

## FreeDOS 1.4

Windows 3.0, Windows 3.1 and Windows for Workgroups 3.11 did not start in
386 enhanced mode on the FreeDOS 1.4 fixtures (kernel 2043, FAT32 386 build).
The same failures occurred in overlays with neither `RDCUDOS.SYS` nor an
RDCU VxD. **Every reading was an emulator reading, each single.**

### Driver-free controls

The controls used UHCI and 8 MB of RAM. The original configurations used
HIMEMX. Each attempt returned to the DOS prompt without reaching Program
Manager.

| Windows and configuration | Startup error |
|---|---|
| Windows 3.0, original configuration | Fragmented conventional memory |
| Windows 3.1, original configuration | Unsupported MS-DOS version |
| Windows 3.1, FreeDOS `VERSION=6.22` (confirmed at boot) | Unsupported MS-DOS version |
| Windows 3.1, retail HIMEM (confirmed at boot), DOS low, original `WINA20.386` at the root | Unsupported MS-DOS version |
| Windows for Workgroups 3.11, original configuration with the staged launcher | Unsupported MS-DOS version |

### Transfer readings

The retained `result.json` captures for `w30`, `w31` and `wfw311`
also used UHCI and 8 MB. Windows 3.0 printed:

```text
The conventional memory in your system is fragmented and Windows
cannot run in 386 enhanced mode;
please reboot your computer and try again or else run Windows in
real mode by typing win /r.
```

Windows 3.1 and Windows for Workgroups 3.11 each printed
`ERROR: Unsupported MS-DOS version.` All three returned to the DOS prompt.

The DOS driver stopped its USB controllers and returned the SIS at
`1605h`. The trace reached `1606h` with generation 1 still in phase
`00h`. A separate Windows 3.1 reading with the rebuilt transfer kit
again returned early with the unsupported-version error. The FreeDOS
readings establish the startup failure and the DOS-side stop and SIS
return. No offer acceptance, DMA publication, XMS free or controller
restart was observed on FreeDOS. The incomplete hand-overs leave
controller writes during a complete transfer unmeasured.

The earlier FreeDOS readings exercise the V86 guard in
[dos-host-handover.md](dos-host-handover.md), WINSIM in
[dos-host-handover-offer.md](dos-host-handover-offer.md), and Windows 3.0
real mode in [dos-host-win3-setup.md](dos-host-win3-setup.md). The setup
record also documents standard-mode startup failures. See the
[MS-DOS 6.22 section](#ms-dos-622) for the
completed transfers.

### Limitation

Windows enhanced mode does not start on the FreeDOS 1.4 fixtures, with or
without the RDCU drivers. The FreeDOS 1.4 transfer readings stop at the
DOS-side stop and the SIS return at `1605h`: no offer acceptance, DMA
publication, XMS free or controller restart is read on FreeDOS.
FreeDOS coverage of the hand-over stays at the V86 guard, WINSIM and the
driver-free controls above. The MS-DOS 6.22 section holds the completed
transfer readings. No other FreeDOS configuration is to be tried.
