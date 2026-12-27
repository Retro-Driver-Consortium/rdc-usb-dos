# Writing a program or driver for the DOS driver

This guide is for authors of DOS and Windows programs and drivers who want to use `RDCUDOS.SYS` from their own code. You need no knowledge of this repository.

- This page: what the interface is, which file to take, and a first program step by step.
- [Integration](integration.md): copying the header, compilers and settings, versions, memory and calling rules.
- [Reference](api.md): every function, its inputs, results and status codes.

## What the interface is

`RDCUDOS.SYS` answers on INT 2Fh. A program finds it, fills a 32-byte request block and makes one call. Through it a program can:

| Do | Functions |
|---|---|
| Ask what the driver runs on: version, controllers, devices, disks, the log | the query functions |
| Talk to a USB device no driver of ours serves | the USB functions, 00A0h to 00A9h |
| Use USB serial ports, sound and cameras | their functions |

A device that the driver's own class drivers serve, such as a keyboard, a mouse, a disk or a serial port, cannot be taken over. The pointer functions are reserved: a program or driver of your own must not use them.

The driver is linked to nothing of yours: there is no library. You include one header file.

## The files

| File | For |
|---|---|
| `rdcuapi.h` | C, 16-bit and 32-bit |
| `rdcuapi.inc` | NASM |
| `LICENSE-MPL` | the licence of the two files and of the examples; in the download it is at the root |
| `examples/` | the programs of this guide |

They are in `src/include` and `docs/using/examples` of the source, and in the folder `DEV` of the download. The headers and the examples are under the Mozilla Public License 2.0: you may put them into your own program, open or closed, and if you change one of these files you make that changed file available under the same licence. Keep the notice at the top of each file.

The download holds these files under upper-case names. DOS and Windows do not tell the cases apart; on a system that does, rename them to lower case before you build.

## Step 1: find the driver

The driver takes one of the INT 2Fh ids C0h to FFh, whichever is free when it loads. Ask each in turn with AL=00h and BX, CX and DX zero. The driver is the one that answers AL=FFh, BX=`RDCU_MX_BX`, CX=`RDCU_MX_CX`. It returns:

- DX: the interface's version, the major number in DH and the minor in DL;
- ES:DI: the public block, which starts with the four bytes `RDCB`.

Take the answer only where the signature is there and the major number is the one your header was written for (`RDCU_API_MAJOR`), with the whole version at least `RDCU_API_VERSION`. The id does not change while the driver runs.

`ex_find` in [rdcuexc.h](examples/rdcuexc.h) does this; in assembler it is the first part of [rdcuex1.asm](examples/rdcuex1.asm).

## Step 2: make a call

The call is INT 2Fh with AH=the id, AL=01h, ES:BX=your `struct rdcu_apireq`, and CX zero. Set the fields you use and set every other field to zero:

| Field | Meaning |
|---|---|
| `fn` | the function, `RDCU_FN_...` |
| `status` | the answer, also returned in AX |
| `arg0`, `arg1`, `arg2` | arguments of the function |
| `buflen` | the size of your buffer in bytes |
| `retlen` | the answer's length, or a value the function names |
| `buf` | your buffer: segment in the high word, offset in the low word; 0 for none |
| `rsv` | 0 |

The request block and the buffer are read and written during the call only, with one exception: the ring given to `RDCU_FN_AUD_OPEN` stays in the driver's use until the stream is closed ([sound](api.md#sound)).

Read the status from AX. When the driver is busy it answers AX=`RDCU_E_BUSY`, often without touching the block; try again after a clock tick (`RDCU_FN_USB_POLL` with reason 6 is the exception: its ticket has ended). `ex_call` in [rdcuexc.h](examples/rdcuexc.h) does this.

## Step 3: ask about the driver and list the devices

[rdcuex1.c](examples/rdcuex1.c) asks `RDCU_FN_INFO` for the version and then `RDCU_FN_USBTREE` for the list of controllers and devices. A list is answered whole or not at all. Call it without a buffer first: the answer is `RDCU_E_SMALL` and `retlen` holds the bytes needed. [rdcuex1.asm](examples/rdcuex1.asm) is the same in assembler.

## Step 4: a USB transfer

[rdcuex2.c](examples/rdcuex2.c) reads a device's descriptor:

1. `RDCU_FN_USB_IDENT` with the device's id from the list gives its generation number and says whether it can be opened.
2. `RDCU_FN_USB_OPEN` with the id and the generation gives a handle.
3. `RDCU_FN_USB_CONTROL` starts the transfer and gives a ticket.
4. `RDCU_FN_USB_POLL` with the ticket answers `RDCU_E_PENDING` until the transfer is done, then copies the data.
5. `RDCU_FN_USB_CLOSE` gives the device back.

No call waits for the device: your program polls, so it can do other work in between.

## Building the examples

With Open Watcom, in the examples folder, with `rdcuapi.h` and `rdcuapi.inc` copied beside them (the `DEV` folder of the download holds them all together, under names in capitals; on a system that tells capitals from small letters, rename them to the names written here first):

```
wcl -bt=dos -ms -i=. rdcuex1.c
wcl -bt=dos -ms -i=. rdcuex2.c
nasm -f bin -I ./ -o rdcuex1a.com rdcuex1.asm
```
