# 0014 - A core image that DOS gave only in part was started, and stopped the machine

**State:** changed and read in QEMU (design record 0002, section 4.38; roadmap question 470, decided under the maintainers' standing instruction, an independent review agreeing; `docs/testing/dos-host-image-length.md`).

## What was observed

86Box 6.0, an Intel 430VX machine, FreeDOS 1.4 started from a copy of its boot floppy with `RDCUDOS.SYS` and `RDCUCORE.BIN` put on it: two runs, the driver's own report of an exception and no prompt, vector `0Eh` at `80021EC0` with `CR2` `012520D6`, and `0Dh` at `80021EA3`. Before it the screen has `Run chkdsk: Bad FAT value: 0x00000b21`, three times. Under MS-DOS 6.22, started from the hard disk of the same machine type, the same driver printed `RDCUDOS: no USB controller started` and `RDCUDOS: not installed`. The controller there is a register stub whose reset never completes.

## The cause

Not the controller. The floppy's image was made wrongly: the files did not fit the disk, and the program that put them there gave clusters past its end (the image is 1,556,368 bytes, and 160 of the 238 clusters of `RDCUCORE.BIN` lie past the last, 2,848). FreeDOS gave the file's first 39,936 of its 121,744 bytes, said `Bad FAT value` for the rest, and returned a short count with no error. `load_core` took the read of 0 bytes as the file's end and started the image: its code from `8000DC00` on was whatever the XMS block held. Both addresses lie past the image's data, which ends at `80021B90`, in its BSS (`80021EC0` is `_ms_base`, `80021EA3` lies in `_tsc_base`, by the map of that build), where no code is: by inference the processor had run on through memory the file should have filled. Nothing of the path where no controller starts was reached. With the files whole, the driver under FreeDOS on the same machine type says that no controller started and the prompt comes.

The lines are WINUSB 1.2's, as they arrived. MS-DOS 6.22 answers such a chain with an error, which `load_core` heeds (`cannot read`); a file cut short by its directory entry stops MS-DOS the same way as FreeDOS.

**WINUSB 1.4-pre** (`src/dos/winstor.asm`, SHA-256 `277f5414891a80828c2f5430ae0524eff49812cc96e7d9c799bc9e37f302cf9b`, `load_core`): not solved, the same loop. Its `src/dos/wuboot.asm` (`1607262f6a4dd2c62afa17e43e7aab3c7ec2c0e06186f96459724875ab2ac6b3`, `load_core`), which reads the disk itself, does not compare the length either.

## The fix

Each read of the file is held to the length its header gives; a shorter or longer file is refused with `RDCUDOS: RDCUCORE.BIN is invalid` before anything is hooked, the XMS block freed. The header's own addresses are checked first (the lengths, their relation, the entries inside the file's part, the stack). The build pads the image to that length (record 0002, section 4.38).

## What is left

A file of the right length whose contents are wrong, with no error from DOS, is started as before (question 470, option (b)).
