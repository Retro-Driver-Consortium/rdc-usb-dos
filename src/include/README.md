# include

Interfaces shared by the drivers, the front ends and the tools: the programming interface and the VxD service numbers. The folder name is proposed (`docs/architecture.md`, "The layout").

| File | What it is | From |
|---|---|---|
| `rdcuapi.h` | The DOS driver's programming interface on INT 2Fh for C, 16- and 32-bit (design record 0007; design record 0011, question 177): the installation answer's words, the public block's offsets, the states, the functions on `AL`, the call's codes built so far and its errors, `struct rdcu_apireq` and `struct rdcu_info` with their offsets; and, from interface 0.3 (record 0007, section 12), `struct rdcu_usbnode`, `rdcu_hc`, `rdcu_input`, `rdcu_diskinfo`, `rdcu_unit` and `rdcu_biosmap`, packed, with their offsets and values; and, from interface 0.4 (record 0007, section 13), `RDCU_FN_SETOPT`'s options and their bounds and `RDCU_FN_FLUSH` | Written new |
| `rdcuapi.inc` | The same list for NASM; `scripts/check-api.py`, run by both builds, stops the build where the two differ (record 0007, section 3.6) | Written new |
| `rdcubhl.h` | The link block of the DOS driver's hand-over to the Windows 9x boot VxD, `RDCU_MSBV_DOSCLAIM` (design record 0051, section 6.1): this repository's byte-compatible copy of the C text rdc-usb-function-drivers keeps in its `src/include/rdcumsbl.h`, with the link's call numbers | Written new |
| `rdcubhl.inc` | Its NASM mirror; `scripts/check-bhl.py`, run by both builds, compares every size and offset of the two and of the function drivers' text where its checkout defines the block | Written new |
