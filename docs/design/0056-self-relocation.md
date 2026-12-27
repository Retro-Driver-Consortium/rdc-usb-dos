# 0056: the Windows 3.x driver relocates itself

## The limit

The real-mode part of Windows reads the tables that stand in a device's file
between its header and its first page (object, page and entry tables, the fixup
page table and the fixup records) into one buffer: 39,740 bytes on Windows 3.0
and 47,932 on 3.1 (the figures MANUAL.md of USBWIN 1.3 gives, under "What
WIN386 of Windows 3.0 / 3.1 loads"). `RDCUW30.386` without its parts has 36,028
bytes there, `RDCUENH.386` 37,052, and 96% of them are fixup records. With the
sound part neither loads. The limit is each file's own.

## What is done

After the link and after every build check that reads fixup records,
`scripts/selfreloc.py` takes the records out of the file, but for those of the
device descriptor block. It puts into the last data object, past everything the
file gives that object and inside the part that is zeroed at
`Sys_Critical_Init`, a small routine and a table of 4 bytes a site: the site's
offset in its object, its object, the target's object and whether the site is
relative to itself. The value left at the site is the target's offset in its
object, or for a relative site the distance it would have with both objects at
one address. The loader is left with the descriptor's own pointers, one for
each object's linear address, one for the descriptor and one for the linked
control procedure. The descriptor's control procedure is the routine.

The routine runs at the first control message, before any other code of the
driver. It finds itself by a call and pop, so it needs no relocation. It adds
the table's checksum (rotate and add) and compares it with the one built into
it; adds each site's base or bases; puts the linked control procedure back into
the descriptor, so that no later message reaches it; and goes on into that
procedure with every register and flag as they came. The clearing of the
uninitialised data that follows wipes routine and table: they cost no memory
afterwards.

- **A damaged table:** nothing is written, one line goes to port `E9h` and the
  call returns with carry set, so that Windows does not keep the device; the
  DOS driver takes its controllers back as where this driver does not start.
- **Applied twice:** a flag in the routine; a second entry, which can only come
  before the descriptor is restored, applies nothing.
- **A second start of Windows:** the file is read anew, so there is nothing to
  carry over.
- **What is refused at the build:** any fixup other than a 32-bit offset or a
  32-bit self-relative one into this file's own objects, a site beyond the
  file's pages or past 16 MB, more than four objects, a control procedure not
  where it is expected.
- **Refused also:** a start address for real-mode or protected-mode entry,
  resources, page checksums, debug data, an object not preloaded or
  discardable, a descriptor pointer not absolute, two records for one site
  that disagree, routine and table not wholly inside what is zeroed. The
  descriptor's V86 and protected-mode API pointers stay the loader's: no
  program can call them before the first control message.
- **The build's check:** the made file, loaded at four chosen addresses with
  the loader's records and then its own table applied, equals the linked file
  loaded at the same addresses, byte for byte, but for the routine and table.
- **Writes:** the routine writes into code objects from ring 0, which the 386
  allows whatever the object's flags say.
- **The release check** runs a second time on the finished files, each read as
  its checked link only where the map names that file's hash. The download's
  builder refuses a linked file by the size of its loader tables.
  Every record of a made file is an absolute address, and the build's check
  holds it to that.

The idea is USBWIN's (and AUDIOWIN's); no line of theirs is taken. Theirs
keeps the relocator in the driver's own assembly and clears the uninitialised
data itself; here the routine is added to the finished file, so the linked
driver, its checks and its entry code stay as they are.
