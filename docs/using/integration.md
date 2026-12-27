# Using the header in your project

[Developer guide](developer-guide.md) - [Reference](api.md)

## Taking the file

Copy `rdcuapi.h` (C) or `rdcuapi.inc` (NASM) into your source tree, with `LICENSE-MPL`. The example programs can be copied the same way, under the same licence. Each file stands alone: the header includes nothing, and the include file needs no other file. Take them from one release, and keep them unchanged so that you can replace them with a later release's. The Mozilla Public License 2.0 covers these files only: your own files keep your own licence. If you change one of the two files and pass your program on, you make the changed file available under the same licence.

## Compilers and settings

The build of this driver compiles these combinations:

| Tool | Combination | What is compiled |
|---|---|---|
| Open Watcom `wcc`, `wcl` | 16-bit DOS, memory models small, medium, compact and large | the header and the C examples |
| Open Watcom `wcc` | 16-bit DOS with structure packing 1 and 8, and 16-bit Windows | the header, with its structure sizes checked |
| Open Watcom `wcc386` | 32-bit flat, DOS and Win32, structure packing 1, default and 8 | the header, with its structure sizes checked |
| NASM | flat binary and OBJ output | the include file, and the assembler example |

Other compilers, Microsoft C among them, are not compiled by this build.

- **Types.** The header uses `unsigned char`, `unsigned short` (16 bits) and `unsigned long` (32 bits). A compiler where `long` is 64 bits cannot use it as it is.
- **Packing.** The structures that need it are inside `#pragma pack(push, 1)` and `pop`. The request block and `struct rdcu_info` need none: every field lies on its own size. Do not rely on a packing switch.
- **Near and far.** The request block is passed in ES:BX and `buf` holds a real-mode segment and offset. In a small or medium model, take `(void __far *)` of your variable to get both. The offset plus the length of one buffer must not pass 10000h, so normalise the address as `ex_far` of the examples does.
- **32-bit programs.** The structures are the same. The interface itself is a real-mode INT 2Fh: a program under a DOS extender or in protected-mode Windows makes the call with DPMI function 0300h (simulate real-mode interrupt), with the request block and every buffer in DOS memory allocated by DPMI function 0100h, and gives their real-mode addresses in the simulated call: ES and BX the request block's segment and offset, `buf` the buffer's segment (high word) and offset (low word). A flat pointer is never put into `buf`.

## Versions

The interface has a version, major and minor. The header's `RDCU_API_MAJOR` and `RDCU_API_MINOR` say which one it describes. This guide describes interface 0.13.

Ask the driver at run time:

- DX of the installation check, or the word at `RDCU_PB_VERSION` of the public block, or `version` of `struct rdcu_info`: major in the high byte, minor in the low byte.
- Compare the major number for equality and the whole word, not the minor byte alone, for "at least": `version >= 0x000D`.

A function the driver does not know answers `RDCU_E_BADFN`; an argument or flag it does not know answers `RDCU_E_BADARG`. A structure is written only up to your `buflen`, and `retlen` says how much was written.

## Rules for every caller

**Zero what you do not use.** `rsv`, and every argument a function does not read, must be zero; so must reserved fields inside structures you pass. Otherwise the answer is `RDCU_E_BADARG`.

**Status.** AX is always set, so take the status from AX. `status` in the block is the same, except when the block was not touched: the driver was busy with another call, or the block's address was refused.

**Flags and registers.** The registers other than AX are preserved. The carry flag has no meaning.

**Where it is safe to call.**

- From a program's normal code, and from a device driver's code after the driver has loaded.
- From a TSR at INT 28h, or on the timer interrupt (INT 08h or 1Ch) after the end of interrupt has been sent to the interrupt controller. Use a request block of your own for each such path. The answer is often `RDCU_E_BUSY`: try again at the next tick (but see `POLL` in the reference: one `BUSY` ends its ticket).
- Not from a hardware interrupt handler, except the calls the reference marks for it (the pointer calls, and `POLL`, `CANCEL` and `CLOSE` of the USB functions).
- A call returns when the driver has answered. Most calls enable interrupts while they run; the pointer calls, and `POLL`, `CANCEL` and `CLOSE`, keep them off for their short step.

**Memory.** For the USB, serial and pointer functions the request block and every buffer must be in conventional memory, below the size the BIOS gives at 0040:0013h, and must not overlap each other. A block or buffer in upper memory or the high memory area is refused with `RDCU_E_BADARG`; take it from AX, since a refused block is not written. A program loaded high (`LOADHIGH`, `DEVICEHIGH`) therefore needs its block and buffers in conventional memory. The serial exchange has the fixed places given in the reference. The port list takes an ordinary request in conventional memory; only a request kept in the serial staging block must name that block's result place (`RDCU_SERXFER_STAGE_RESULT`) with `RDCU_SERPORT_BYTES * RDCU_SERXFER_SLOTS` bytes. The other functions accept real-mode addresses below 1 MB outside the driver's own memory; a sound ring has further rules.

**More than one program.** DOS has one address space and the driver cannot tell your caller from another. Handles and tokens keep cooperating programs apart. Do not guess them and do not share one between DOS boxes of a multitasker.

**Windows.** In Windows 1 and 2, and in Windows 3.x real mode, call INT 2Fh directly. In Windows 3.x standard mode use DPMI as under "32-bit programs". In Windows 3.x 386 enhanced mode the controllers belong to Windows: only some functions are answered (see [the reference](api.md#in-windows-3x-386-enhanced-mode)). An open device, a handle, a pointer registration or a serial session from before Windows started is gone; get it again after Windows ends. No entry for VxDs is offered.

**Suspend and Windows' start.** Handles and tokens end at a suspend, at a restart of the driver and when Windows takes the controllers. Treat `RDCU_E_NODEV` and `RDCU_E_AWAY` as "find the driver again and start over".
