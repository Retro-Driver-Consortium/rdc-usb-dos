# vxd

The shared VxD host is described in record 0010, section 12, and record 0038, section 1. [Record 0038](../../docs/design/0038-win95-driver.md) is proposed. Its roadmap questions are 1056 to 1069.

`rdcuvbt.c` and `rdcuvbtg.c` are the bridge for a separately installed Bluetooth
stack, built with `RDCU_WIN386_BT` alone ([record 0054](../../docs/design/0054-bluetooth-stack-bridge.md)).
