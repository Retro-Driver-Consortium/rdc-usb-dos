# Adapter host tests

From rdc-usb-function-drivers at commit `b721f7e6`, design record 0008;
now built here (design record 0040).

| Files | Purpose |
|---|---|
| `rdcuclcd.c` | Core adapter and class host twin |
| `rdcuclgd.c` | Class binding and storage and HID glues |
| `rdcuclgm.c`, `rdcuclgm.h` | Glue model |

`scripts/test-ctadapt.ps1` and `scripts/test-ctglue.ps1` build these tests
with MSVC 6.0 and Open Watcom 2, including the deliberately altered copies.
