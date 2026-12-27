# scripts/imports

The import lists (roadmap task 0.13, question 17): for each VxD and each 16-bit Windows module the build makes, the service calls or the imports it may use. `scripts/check-imports.py` reads each binary and stops the build on a call or an import its list does not hold; `scripts/build.ps1` and `scripts/build.sh` run it, after its self-tests, on every such binary they build. The approach and the row format are those of rdc-usb-windows's `scripts/check-imports.ps1` and its `scripts/imports/README.md`; the check here is written anew in Python, so that the Windows and the Linux build run the same one (design record 0005, section 5).

The lists here are of the binaries of `candidate/winusb` as `scripts/build.ps1` builds them, WINUSB's file names, drafted with `check-imports.py --report` from those images, each a draft for the maintainers: what each binary uses as built, not yet what each system it loads on provides. When code moves into `src/` with this repository's file names, its binaries take lists of their own names.

## Which list a binary is held to

`<file name>-<kind>.allow`, the file name in lower case as it is built, and the kind `x86` for an LE image (a VxD, whose header names an 80386-family processor) or `win16` for an NE image (a 16-bit Windows program, driver or library): `winusb.vxd-x86.allow`, `winsound.drv-win16.allow`. A binary with no list fails the check; so does an image the check cannot read, and an image of another format (a DOS program, a PE or LX image).

## Format

ASCII with CRLF line endings, as every tracked file. One row per line; blank lines and lines starting with `#` are comments.

```
MODULE!SYMBOL   FLAVOURS   notes to the end of the line
```

- `MODULE!SYMBOL`: the module and what is imported from it. The module is matched without case, the symbol exactly. An import by ordinal is `MODULE!#n`, `n` in decimal, as `KERNEL!#132`; by name, `MODULE!NAME`.
- A VxD service call is `VXD!DDDD.SSSS`: the device id and the service number, four hexadecimal digits each in upper case, the service below `8000` (the jump form, bit 15, is the same service and needs the same row), as `VXD!0001.006C` for VMM's `_MapPhysToLinear`.
- `FLAVOURS`: `all`, or a comma-separated list of build flavours in lower case. This repository builds one flavour (`release`, the check's default); every row here is `all`.
- Notes: what the import or the service is, and where its name was read.

A row given twice (the module a case apart counts as the same row), a row without `!`, a service in another spelling or a flavour list in another form stops the check: a row it misread would be a permission nobody granted.

## What the check reads

An LE image has no import table: a VxD calls VMM and other VxDs by `int 20h` (CD 20) followed by a dword, the service in its low word and the device id in its high word, which VMM patches into a direct call when it first runs. The check lays out every object from its pages and reads every fixup record; every CD 20 whose two bytes no fixup writes is a hit, whatever a fixup writes after them (a fixup over CD or 20 means those bytes are not what is loaded). A fixup that writes in the dword after them, or an object that ends in it, leaves the service unknown: the hit is named with `+fixup` or `+cut`, no list row allows it, and only a SCAN row of the key the file shows can document it. A row's proof bytes hold the whole dword, so a CD 20 the object ends in cannot be documented: it fails, and the link has to change. A byte scan finds a superset of the calls, since CD 20 also turns up inside other instructions, and nothing about the code around a hit decides what it is. A hit that is no allowed service call fails the check, and the message shows the symbol, the offset and the bytes. A person reads them there and, where they are no call, writes a SCAN row in the image's list:

```
VXD!DDDD.SSSS   FLAVOURS   SCAN UNIT PROOF REASON
```

`UNIT` is the source unit the bytes stand in, `PROOF` the instruction bytes in upper-case hex without blanks (seven or more, with one CD 20 whose dword is the row's service), `REASON` what the instructions are. A SCAN row allows no call, and a note that begins `SCAN` with punctuation on it is refused as a row miswritten. It holds only where the image has one hit of its key and the whole file holds its proof bytes once; otherwise the hit counts as a call. A link need not have each row's match, since a match depends on where the units lie. The enhanced mode build and the release check (`scripts/rdcu-package.py --release`, which needs the link maps) apply the one rule, and hold an enhanced mode image's service calls to its list exactly. An LE image with an import module table, an import fixup, a fixup through the entry table, a malformed fixup record, or a page that is not the file's own bytes is refused.

A CD 20 whose two bytes lie in an image's 32-byte package ID (`_rdcu_vxd_package`, found by the link map) is no hit: the ID is a hash of the sources. The build checks that the 32 bytes at that symbol are the ID; a hand-made map could mislead the release check run alone.

An NE image's imports are the relocation records of its segments of the import kinds, by ordinal or by name, the module named through the module-reference table and the imported-names table. A segment, a table or a name outside the file, a module index outside the table, or a record of a source type or flags the format does not define is refused.

`check-imports.py --report <binary>...` prints what an image uses, to draft a list. `check-imports.py --self-test --work <folder> <binary>...` plants faults into copies of the binaries in that folder and fails unless the check refuses each: a service call in each VxD and its jump form, an import by an ordinal the list does not hold and an import moved to another module in an NE module, a truncated image, a missing list, a row given twice, a malformed row, a service in lower-case hex, and a DOS program.
