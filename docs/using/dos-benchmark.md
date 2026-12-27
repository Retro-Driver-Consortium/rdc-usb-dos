# The disk read benchmark, RDCUBNCH.EXE

`RDCUBNCH.EXE` measures sequential disk throughput. It reads a DOS drive
or a disk served by `RDCUDOS.SYS`, or writes and reads back a new file.
It is a 16-bit real-mode DOS program that allocates a 64 KB buffer in
conventional memory. It is the counterpart of WINUSB 1.2's
`DSKBENCH.EXE` (WINUSB commit `931b07f`).

Only the file benchmark writes to disk. It creates a new file and attempts to delete it at the end.

## Running it

1. Choose one target. Use the switches below to set the amount of data,
   block size or starting sector. A switch may start with `/` or `-`, in
   capitals or not.
2. Run the corresponding command at the DOS prompt.

   ```
   RDCUBNCH {d: | /D:d} [/M:mb] [/B:sectors] [/S:start]
   RDCUBNCH /U:disk [/M:mb] [/B:sectors] [/S:start] [/N]
   RDCUBNCH /F:file [/M:mb] [/B:sectors]
   ```

3. Read the throughput in the result. For a run under one second, repeat
   with a larger `/M` if the target has enough space.

| Switch | What it does |
|---|---|
| `d:` or `/D:d` | Reads DOS drive `d:` from its sector `/S` on, through DOS. If the first read through INT 25h fails, tries INT 21h `7305h` and names that call in the `Reading` line if it succeeds. The drive must support one of these calls, whether it is a hard disk, a USB stick or a RAM disk. The driver need not be loaded |
| `/U:disk` | Reads disk `disk` (0 to 255) of the DOS driver raw, from its sector `/S` on: the number `RDCUTRDO /P` shows as `diskn` (`dos-tool.md`). Needs `RDCUDOS.SYS` |
| `/N` | With `/U` only: the device and the controller are read and nothing is copied into DOS's memory, so that the copy's time is left out |
| `/F:file` | Writes `file`, which must not exist, with `/M` megabytes, closes it, reads it back and attempts to delete it. Gives the write's rate and the read's |
| `/M:mb` | The megabytes read, 1 to 4095; 32 when not given |
| `/B:sectors` | Accepts 1 to 65,535 sectors per read. The default is as many as make 32 KB (64 sectors of 512 bytes). The effective count is capped at what fits in 65,535 bytes: 127 sectors of 512 bytes or 15 of 4,096 bytes |
| `/S:start` | The first sector read, given as one to nine decimal digits (0 to 999,999,999). Defaults to 0. Not with `/F` |
| `/?` | The usage |

A raw run stops at the disk's end. If the disk has more than
4,294,967,295 sectors, the benchmark uses 4,294,967,295 as its internal
exclusive end. A start sector (`/S`) at or past the effective end is refused.
A successful run that reads the amount requested by `/M` ends normally.
If the requested sector count exceeds the space before the effective end,
a successful run prints `The disk ends at sector n.`, where `n` is the
first sector outside that limit.
A drive's run past the drive's end ends in a read error at its end.

## What it shows

```
Reading 16 MB from disk0 (USB Flash Disk) in 64-sector blocks...
Raw disk: 16384 KB in 20.21 s = 810 KB/s (0.79 MB/s)
```

Timing uses the BIOS clock, which steps by about 55 ms. The benchmark flags runs under one second.

What a run measures:

- **A DOS drive**: DOS and everything below it, a disk cache included. A cache such as SMARTDRV may hold what was read before, and then gives its own speed.
- **A raw disk**: the driver, USB storage device and controller. Use `/N` to leave out
  the copy into DOS memory.
- **A file**: DOS's file system, its buffers and any disk cache; with a cache that keeps written data, the read back is the cache's speed.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | The run was done |
| 1 | The usage was shown (`/?`, nothing to read, or a switch not understood), there was not enough memory, or `/U` could not find a driver with a matching interface major version |
| 2 | The driver stands aside, Windows has the USB controllers, the driver's image failed to start, or the driver stayed busy |
| 3 | No such drive or disk, no medium, a read or write failed, or the file already existed or could not be created, opened, closed or deleted |
