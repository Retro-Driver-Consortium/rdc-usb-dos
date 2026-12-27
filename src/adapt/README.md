# The core adapter and class glues

The adapter and class glues came from rdc-usb-function-drivers at commit `b721f7e6`
(its design records 0008 and 0016; its record 0051 and this repository's
record 0040 move them here). This host builds them with the core and
function-driver contracts. The DOS UAS wrappers were written here.

| Files | Purpose |
|---|---|
| `rdcuclad.c`, `rdcuclac.h` | The class contract over the core host contract |
| `rdcuclch.c`, `rdcuclch.h` | The class host twin |
| `rdcuclcb.c`, `rdcuclcb.h` | Class binding |
| `rdcumssg.c`, `rdcumssg.h` | Storage glue and its declarations |
| `rdcuhdsg.c`, `rdcuhdsg.h` | HID glue and its declarations |
| `rdcuuasx.c`, `rdcuuasx.h` | DOS allocation ownership and the UAS unit-probe recovery limit |
| `rdcumsux.c` | USB-backed storage bridge for UAS |
