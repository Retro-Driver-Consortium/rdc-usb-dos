# Enhanced-mode pool model

Roadmap task 7.2, design record [0010](../design/0010-enhanced-mode-driver.md),
sections 6.3 and 19.3. The test models the planned extension of the shared
`rdcvheap.c` allocator with separate VMM and XMS backing ranges. It uses
synthetic inputs for grant and demand. Production rungs still need
measurements.

## Build-host reading

Repository baseline `bcd24715` with the pool fixture in the working tree.
Run from the repository root under WSL:

```sh
python3 -B tests/win386/enhpoolalt.py --cc gcc --work obj/win386/enhpool
```

WSL GCC 15.2.0 compiled the C99 fixture with warnings treated as errors.
The fixture passed 55 checks. All 12 altered copies compiled and failed
at their designated checks.

- The heap uses the entire contiguous VMM allocation.
  The model accepts physical page `0FFFFFh` as the final page of the
  grant and rejects a grant reaching page `100000h`.
- DMA uses whole pages from a separate, page-aligned locked XMS range.
  The model checks physical alignment, a request's 64 KB boundary and
  inclusive last-address limit, and the backing range's 4 GB ceiling.
  Invalid request shapes and exhaustion have different results. Failed
  requests leave the DMA cursor and returned address untouched.
- Keep holds the whole XMS block at exit even when the VMM heap is
  released. A missing shutdown proof also retains XMS. A retained block
  is closed to new allocations.
- Does `RdcuSvcDmaFree` return pages for reuse after a proved halt or
  fence? The pinned helper has no DMA free operation. The fixture treats
  DMA free as a no-op and charges skipped and freed pages until teardown.
  A decision on reuse belongs with the shared allocator extension.
  Heap accounting uses a fixture high-water mark. The model exercises
  capacity and placement, with memory contents and heap free-list
  behavior outside its scope.

## Fixture rungs

All sizes in the table are 4 KB pages. Each controller trace includes
keyboard and stick requests. The synthetic OHCI trace loses pages to
placement constraints at the fixture XMS base. The combined trace fits
the middle rung, using 33 of its 128 VMM heap pages at peak and all 24
XMS pages including placement losses.

| Machine | VMM and XMS page budgets | UHCI | OHCI | UHCI and OHCI |
|---|---:|---:|---:|---:|
| 4 MB | 64 and 12 | 64 and 12 | Decline | Decline |
| 8 MB | 128 and 24 | 128 and 24 | 128 and 24 | 128 and 24 |
| 16 MB | 256 and 48 | 256 and 48 | 256 and 48 | 256 and 48 |

The fixture tries the largest eligible rung first, subject to the two
budgets and the controller trace. A smaller XMS budget can force a lower
rung. If no rung fits or the XMS reservation fails, the model records an
internal decline before the DOS stop, then takes the prior startup
chain. A failed XMS lock releases the partial reservation. After an
offer, a short or out-of-range VMM grant at `Device_Init` causes a
decline before controller access.

## Guest readings owed

- Read the largest contiguous VMM allocation granted at `Device_Init`
  on Windows 3.0 and 3.1, each at 4, 8 and 16 MB. This gives six VMM
  readings. Read the usable locked XMS capacity separately.
- Measure heap and DMA demand independently for small UHCI and OHCI
  sets with a USB keyboard and stick. Include controller and class
  state, stacks, alignment, boundary loss and staging. Use the DOS
  model's 3,840 KB as a sizing input and derive the rungs from the
  measured sets and grants. Record which inventory fits each rung.
