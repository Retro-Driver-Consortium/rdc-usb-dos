# COMM.DRV's exports, what USER imports from it, and the COM port settings, on Windows 3.0, 3.1 and Windows for Workgroups 3.11

Readings for design record 0016, sections 5.2 and 5.3 (roadmap task 14.6): each system's `COMM.DRV` export table, what its `USER.EXE` imports from `COMM`, the `COMnBase`, `COMnIrq` and `COMnFIFO` settings its modules name, and where a UART's base and interrupt come from. Static readings of the installed files and of the Windows 3.1 DDK's communications driver source; no guest was started. The files were copied out of the guests' disks, which were opened read-only and not written.

## What was run

Branch `wt/commexp`, from `dev` at `7017949`. The files were read from the baseline's installed Windows 3.0 and Windows 3.1 disks and from the Windows for Workgroups 3.11 base image, with the file reader of `tests/dos-host/hostrun.py`, and dumped with `tests/dos-host/nedump.py` (Python 3.14.4):

```
python tests/dos-host/nedump.py --image DISK.IMG --file /WINDOWS/SYSTEM/COMM.DRV
python tests/dos-host/nedump.py --image DISK.IMG --file /WINDOWS/SYSTEM/USER.EXE --imports COMM
```

The Windows 3.1 DDK's communications driver source was read as text from the maintainers' kit (`win16ddk.iso`, SHA-256 `1d8ee1917880c6ea5ea7f77e8075dfa864fe0872abb0d0cde45b0e9d00e5e523`, `tools/README.md`), under `WIN31\DDK\286\COMM\`: `IBMSETUP.ASM` (SHA-256 `69402b47add644b639367a9fe4b6beb806d70e7f26f3d89bd19af08d3c5b176c`), `IBMCOM.INC` (`a2e8e1ffd31124b7c92e6880ae0b4e76c46e4e29b018af19a6d7d1a0eb62590d`), `COMM.DEF` (`045142123c4cfd70883bfc0b0dc287ade105347b95c911b3cf6785b2bd3c1ad3`) and `MESSAGES\USA\COMMMSG.ASM` (`e091139471ce98171542cd72c2da51def6eadc64ad69983b1effa7d8e3c7cc3c`). Nothing of it is carried into this repository.

`nedump.py` gained the `--imports MODULE` reading for this record: the module reference table names the imported modules, and each segment's relocation records of the import kinds (the flags' bits 0 to 1, 1 an ordinal and 2 a name) give the target, its ordinal or name, and the places that call it; a record without the additive flag is a chain whose places are followed to its 0xFFFF end. Each place is checked to lie in its segment's data; the rest of the relocation record is not read. The same command prints a file's size and SHA-256.

The files read, as extracted:

| Guest | File | Bytes | SHA-256 |
|---|---|---|---|
| Windows 3.0 | `/WINDOWS/SYSTEM/COMM.DRV` | 7,088 | `dee1aae7c01ea70e906d2c89a78a4bd325eec900423e5274bda0ef6e9f1eca80` |
| Windows 3.0 | `/WINDOWS/SYSTEM/USER.EXE` | 231,680 | `609f8945fd73e084851f99b515c534eb68a1db8dc0c1b556d81c105dccef666c` |
| Windows 3.0 | `/WINDOWS/SYSTEM.INI` | 1,155 | `ff109e0c3429d94050a84c2a51efe6d9aa6ef449565b461283220f57e91babd5` |
| Windows 3.0 | `/WINDOWS/SYSTEM/WIN386.EXE` | 516,728 | `79af4532d1a7f0c439e3b4ec586de23723fd8735d866feff511d631e90b91f9a` |
| Windows 3.1 | `/WINDOWS/SYSTEM/COMM.DRV` | 9,280 | `5d320cb5eaf6c2ccaa8bd71ade1a04bca810a57f41db691ae0b6454fe81f0dbf` |
| Windows 3.1 | `/WINDOWS/SYSTEM/USER.EXE` | 264,016 | `6832b5262f6144b91e070a9a9b0b236e6d69a8a0a05233de66029beef6f23b2c` |
| Windows 3.1 | `/WINDOWS/SYSTEM.INI` | 1,506 | `0b472ffdda1d59b83475ad09d85eab68f7a787d572941c1f01b47cb733ab698c` |
| Windows 3.1 | `/WINDOWS/SYSTEM/WIN386.EXE` | 544,789 | `6006860ae1003114583d70a1c6447247e1280a99633202912092a5f06a0c22a5` |
| WfW 3.11 | `/WINDOWS/SYSTEM/COMM.DRV` | 5,968 | `ebe3054210c1d1787e51824a1da9fa0e432e922786f5c9c99e6a06856ee95090` |
| WfW 3.11 | `/WINDOWS/SYSTEM/USER.EXE` | 264,096 | `79ab2d990adf19360d768fa20f2fb05b9e2850601214a492fe8c94addd5b0b22` |
| WfW 3.11 | `/WINDOWS/SYSTEM.INI` | 2,087 | `4a540adf7dbfb276b0e7475fd52bdf1470a4f7153c2cbf92b19c474e4fe0e1fa` |
| WfW 3.11 | `/WINDOWS/SYSTEM/SERIAL.386` | 11,112 | `fe17e00afe2c5ea65e61a7fa041dc09c21522a5ade7661ecf79ece83515bd532` |
| WfW 3.11 | `/WINDOWS/SYSTEM/WIN386.EXE` | 577,557 | `772dfe819bdc3d371fd716d1d9cbc515a5af36a97924521eb2ee3a1f83a64f20` |

The key names below were found as printable strings of these files and, where the code builds them from pieces, by the code's references to the pieces' offsets in the data segment. No module was disassembled whole and no default value was run.

## The exports

`COMM.DRV` is a New Executable on all three systems, module `COMM`, description `Windows Communications Driver`. Each table below is the entry table's exported entries, ordinal, name and segment:offset; an entry that is present but not exported is shown as private.

| Ordinal | Windows 3.0 | Windows 3.1 | WfW 3.11 |
|---|---|---|---|
| 1 | `INICOM` 1:0000 | `INICOM` 2:0000 | `INICOM` 1:0042 |
| 2 | `SETCOM` 1:0019 | `SETCOM` 2:0019 | `SETCOM` 1:01F0 |
| 3 | `SETQUE` 1:0032 | `SETQUE` 2:0032 | `SETQUE` 1:0288 |
| 4 | `RECCOM` 1:004E | `RECCOM` 2:004E | `RECCOM` 1:032C |
| 5 | `SNDCOM` 1:0073 | `SNDCOM` 2:0096 | `SNDCOM` 1:03DA |
| 6 | `CTX` 1:008F | `CTX` 2:00B2 | `CTX` 1:0420 |
| 7 | `TRMCOM` 1:00AB | `TRMCOM` 2:00CE | `TRMCOM` 1:0462 |
| 8 | `STACOM` 1:00C4 | `STACOM` 2:00E7 | `STACOM` 1:04EE |
| 9 | `CEXTFCN` 1:00E4 | `CEXTFCN` 2:0107 | `CEXTFCN` 1:0530 |
| 10 | `CFLUSH` 1:0100 | `CFLUSH` 2:0123 | `CFLUSH` 1:06D4 |
| 11 | `CEVT` 1:0120 | `CEVT` 2:0143 | `CEVT` 1:0714 |
| 12 | `CEVTGET` 1:013C | `CEVTGET` 2:015F | `CEVTGET` 1:077E |
| 13 | `CSETBRK` 1:0158 | `CSETBRK` 2:017B | `CSETBRK` 1:07C8 |
| 14 | `CCLRBRK` 1:0175 | `CCLRBRK` 2:0198 | `CCLRBRK` 1:0808 |
| 15 | `GETDCB` 1:0192 | `GETDCB` 2:01B5 | `GETDCB` 1:0848 |
| 16 | `WEP` 2:03EC | `WEP` 2:021F | `WEP` 1:097A |
| 17 | `SUSPENDOPENCOMMPORTS` 1:0908 | `SUSPENDOPENCOMMPORTS` 2:0A46 | not exported |
| 18 | `REACTIVATEOPENCOMMPORTS` 1:0974 | `REACTIVATEOPENCOMMPORTS` 2:0A47 | not exported |
| 19 | private 1:01CD | `COMMWRITESTRING` 2:01D2 | `COMMWRITESTRING` 1:08A2 |
| 20 | private 1:01B0 | `READCOMMSTRING` 2:0073 | `READCOMMSTRING` 1:038A |
| 100 | none | `ENABLENOTIFICATION` 2:01F9 | `ENABLENOTIFICATION` 1:0908 |
| 101 | none | private 2:0226 | none |

- **Windows 3.0** has 20 entry-table entries, 18 of them named and exported: ordinals 1 to 18. Ordinals 19 and 20 are entries of the table that are not exported, and there is no 100. Its USER imports 4 and 5 and not 19 or 20.
- **Windows 3.1** has 22 entries, 21 named: 1 to 20 and 100 exported, 101 private.
- **Windows for Workgroups 3.11** has 19 entries, every one named and exported: 1 to 16, 19, 20 and 100. It exports neither 17 nor 18; its ports are the work of its `VCOMM.386` and `SERIAL.386`, which its `SYSTEM.INI` loads.

## What USER imports from COMM

`USER.EXE` of each system imports the module `COMM` and takes ordinals 1 to 15 from it, each once, by ordinal; no import by name, and no import of ordinal 16, 17, 18, 19, 20, 100 or 101.

| Ordinal | Windows 3.0, segment:offset | Windows 3.1, segment:offset | WfW 3.11, segment:offset |
|---|---|---|---|
| 1 | 39:00D5 | 40:00EB | 40:00EB |
| 2 | 39:0126 | 40:0176 | 40:0176 |
| 3 | 39:00C5 | 40:00DB | 40:00DB |
| 4 | 39:01D4 | 40:028A | 40:028A |
| 5 | 39:028D | 40:038C | 40:038C |
| 6 | 39:073B | 40:08B2 | 40:08B2 |
| 7 | 39:02DE | 40:03E4 | 40:03E4 |
| 8 | 39:031D | 40:0432 | 40:0432 |
| 9 | 39:07B3 | 40:0957 | 40:0957 |
| 10 | 39:079E | 40:0938 | 40:0938 |
| 11 | 39:0750 | 40:08CE | 40:08CE |
| 12 | 39:0765 | 40:08EA | 40:08EA |
| 13 | 39:0777 | 40:0903 | 40:0903 |
| 14 | 39:0789 | 40:091C | 40:091C |
| 15 | 39:0145 | 40:01A0 | 40:01A0 |

The module reference table of Windows 3.0's USER is `SYSTEM, KEYBOARD, MOUSE, DISPLAY, SOUND, COMM, KERNEL, GDI`; of Windows 3.1's and WfW's, `KERNEL, GDI, SYSTEM, KEYBOARD, MOUSE, DISPLAY, SOUND, COMM`. The import records read are 646, 701 and 701.

So `SUSPENDOPENCOMMPORTS`, `REACTIVATEOPENCOMMPORTS`, `COMMWRITESTRING`, `READCOMMSTRING` and `ENABLENOTIFICATION` are not static imports of any of the three USERs: a system that calls one does so after the load, and what it does with a driver that does not export it is not read here. A driver that takes `COMM.DRV`'s place still has to carry the exports its system's USER imports at load time, the fifteen above. Which optional ordinals each USER looks up is roadmap question 852.

`scripts/check-imports.py --report` reads Windows 3.0's USER whole and lists `COMM!#1` to `COMM!#15`, one each, as `nedump.py` does. On Windows 3.1's and WfW's USER it stops at segment 23's relocation 16: a chained far pointer whose 4-byte write at `0DCBh`, two bytes before the segment's 3,533-byte end, reaches into the segment's `minalloc` of 3,535, a place its check does not allow. That is the check's reading of the file, not a fault of the file found here, and it does not change the import list; it is why the 3.1 and WfW tables above rest on `nedump.py` alone.

## The COM port settings

The settings a module names, per system, as printable strings and, where shown, as code references to the pieces:

| Key | Windows 3.0 | Windows 3.1 | WfW 3.11 |
|---|---|---|---|
| `COMnBase` | `COM1BASE` to `COM4BASE` in `WIN386.EXE` | built from `COM`, `BASE` in `WIN386.EXE`, and `COMM.DRV` reads `COMnBASE` from `[386Enh]` | `COM1BASE` in `SERIAL.386`; `WIN386.EXE` builds it from `COM`, `BASE`; `SYSTEM.INI` writes `COM3Base` and `COM4Base` |
| `COMnIrq` | `COM1IRQ` to `COM4IRQ` in `WIN386.EXE` | built from `COM`, `IRQ` in `WIN386.EXE`; `COMM.DRV` reads `COMnIRQ` | `COM1IRQ` in `SERIAL.386`; `WIN386.EXE`; `SYSTEM.INI` writes `COM3Irq` and `COM4Irq` |
| `COMnFIFO` | not named | `COMM.DRV` reads `COMnFIFO` | `SERIAL.386` names `COM1Fifo` |
| `COMnTxFifo` | not named | not named | `SERIAL.386` names `COM1TxFifo` |
| `COMnRxTrigger` | not named | not named | `SERIAL.386` names `COM1RxTrigger` |
| `COMnForcedSR` | not named | `COMM.DRV` reads `COMnFORCEDSR` | `SERIAL.386` names `COM1FORCEDSR` |
| `COMnAutoAssign` | `COM1AUTOASSIGN` to `COM4AUTOASSIGN` | built in `WIN386.EXE` | built in `WIN386.EXE` |
| `COMBoostTime` | `COMBOOSTTIME` in `WIN386.EXE` | `COMBOOSTTIME` in `WIN386.EXE` | `COMBOOSTTIME` in `WIN386.EXE` |
| `COMIRQSharing` | `WIN386.EXE` | not named | not named |

The strings as the files hold them:

- Windows 3.0's `WIN386.EXE` holds `COMBOOSTTIME`, `COM1BASE`, `COM2BASE`, `COM3BASE`, `COM4BASE`, `COM1IRQ` to `COM4IRQ`, `COM1AUTOASSIGN` to `COM4AUTOASSIGN` and `COMIRQSHARING`. Its `COMM.DRV` names none of them and holds no `386ENH` or `SYSTEM.INI` string.
- Windows 3.1's `WIN386.EXE` holds `COMBOOSTTIMEBASE`, `IRQ`, `AUTOASSIGN` and `COM`, which its code combines; its `COMM.DRV` holds `386ENH`, `SYSTEM.INI`, `COM`, `BASE`, `IRQ`, `FIFO` and `FORCEDSR`. The routine at segment 2 offset `0BD2h` writes the port's digit at data offsets `04A1h`, `04AAh`, `04B2h` and `04BBh`, which complete `COM1BASE`, `COM1IRQ`, `COM1FIFO` and `COM1FORCEDSR`; each is then read by a call to `KERNEL`, four calls with `386ENH` and `SYSTEM.INI` among their arguments.
- WfW's `SERIAL.386` (its own version string `DOS386 SERIAL Device (Version 4.0)`) holds `COM1BASE`, `COM1IRQ`, `COM1TxFifo`, `COM1FORCEDSR`, `COM1Fifo` and `COM1RxTrigger` in one block, with `COM2`, `COM3` and `COM4` beside them. Its `COMM.DRV` names no key and holds no `SYSTEM.INI` string.
- The shipped `SYSTEM.INI` of Windows 3.0 and of Windows 3.1 holds no `COMnBase`, `COMnIrq` or `COMnFIFO` at all, in `[386Enh]` or elsewhere. WfW's holds `COM3Irq=4`, `COM3Base=03E8`, `COM4Irq=3` and `COM4Base=02E8` in `[386Enh]`; `COM1` and `COM2` are absent there too.

So on these installed systems `COM1` and `COM2` have no setting in `SYSTEM.INI`: Windows 3.1's own driver takes the base from the BIOS's table and the interrupt from its built-in table, as the DDK's source below shows, and Windows 3.0's driver, which holds no `SYSTEM.INI` string, has its values built in. The installed binaries' own tables are not read here. `COMnFIFO` exists on Windows 3.1 and WfW only, under that spelling on 3.1 and as `COMnFifo` on WfW; WfW adds `COMnTxFifo` and `COMnRxTrigger`, whose meaning is not read here.

## Where the base and the interrupt come from

The BIOS data area's table at `40:00h` holds four words, the I/O base addresses of COM1 to COM4 in that order (`RS232B equ 0h` in the DDK's `IBMCOM.INC`); it holds no interrupt number, so the interrupt cannot be read there.

The DDK's communications driver source is module `COMM`, description `Windows Communications Driver`, and its `COMM.DEF` names the exports the installed Windows 3.1 `COMM.DRV` has; its `COMMMSG.ASM` holds the key strings `386ENH`, `SYSTEM.INI`, `COMnBASE`, `COMnIRQ`, `COMnFIFO` and `COMnFORCEDSR`, as the installed driver's strings do. `IBMSETUP.ASM` reads them this way:

- `FindCOMPort` takes the base from `40:00h` (`es:[bx+RS232B]`) for COM1 to COM4, falls back for a zero entry to `COMnBase` (`GetComBase`) and, for COM3, to `3E8h`; a port with no base is `IE_HARDWARE`.
- `GetPortIRQ` reads `COMnIrq` from `[386Enh]` with a default from `default_table db 4, 3, 4, 3, 0`, the values for COM1 to COM4; a returned 0 or a value above 15 makes the port `IE_HARDWARE` (`fcp_invalid`).
- `LoadLib` changes COM3's default to 3 on the PS/2 models it recognises and COM1's default to 3 where `40:00h`'s first word is `2F8h`.

So the interrupt is the driver's own default table overridden by `COMnIrq`, not a value in the BIOS's table. The installed Windows 3.1 `COMM.DRV`'s table bytes and the Windows 3.0 driver's own table are not read; the DDK's source is the evidence for 3.1's order, not a run of either system and not a reading of the installed 3.0 driver.

The extracts were made outside the repository, for this reading; they are not tracked, and the repository holds none of them.

## What this changes

Record 0016, section 5.2, gains the `WEP` ordinal 16 and the three tables' differences: Windows 3.0 has no exported 19, 20 or 100, WfW 3.11 no 17 or 18, and every USER imports 1 to 15 alone. Its section 5.3's settings are these, its UART base and interrupt order is the DDK's Windows 3.1 driver's, and the differences by system are roadmap questions 852 to 854; question 853's recommendation is corrected, the interrupt not coming from the BIOS's table, which holds base addresses alone.

## In a guest

Not read in a guest. Every line above is a static reading of an installed file or of the DDK's source: no Windows was started and no driver was loaded. A reading that would show which optional exports a USER looks up after the load, and a run that would show what a port without a `SYSTEM.INI` key takes for its base and interrupt, are not made.
