# 0018 - Win386 host pump model overflows its stack under WSL

**State:** open; the failure is in a host check, not a product fault. Raise and read the pump model failure separately from the task 7.3 input checks.

## What was seen

Under WSL with Open Watcom, the existing `tests/win386/hostalt.py` check
fails with a stack overflow in the Windows 3.0 pump model. The cause is
unknown. The before and after Win386 image comparisons in
[`win386-input-model.md`](../testing/win386-input-model.md) used builds
with this check skipped. Both pairs of images compared byte for byte.
