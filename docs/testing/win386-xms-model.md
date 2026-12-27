# Enhanced-mode XMS hand-over model

Roadmap task 7.2, slice A. Design record 0010, sections 4.1 to 4.5, 6.3,
19.2, 19.3 and 19.8. Production has no separate XMS DMA hand-over path.
This host fixture models decisions using injected inputs and outcomes.

## What the fixture covers

- At `1605h`, DOS checks the target and whether a pool rung fits, then
  allocates in KB and locks a separate DMA reservation before stopping its
  controllers. The fixture supplies the rung decision and request size.
  After the stop, the offer links the prior startup chain and carries the
  physical base and byte size of the whole pages inside the reservation.
  The proposed Branch B version 2 descriptor carries those two 32-bit values.
  DOS keeps the reservation state private. The checks cover zero and
  fractional-KB sizes, base and length alignment, an empty usable span,
  the last page below 4 GB, addresses at or above 4 GB, and wrapping ranges.
- The address parameters cover an identity result as expected with HIMEM,
  an identity result that needs page trimming, and an EMM386-like case
  where the reported address differs from the known physical address.
  The fixture declines the mismatch because it cannot establish a
  physical address for DMA. These inputs are assumptions for the model.
  Both this address mismatch and the known wrong target at `1605h` go
  beyond the record's earlier rules. Section 19.2 now lists them as
  owed design and gives both the `/NOVXD` fallback. Detection still
  needs design and guest readings.
- Allocation failure, lock failure, an unusable range, failure to fit a
  rung, and a known wrong-target image record a DOS-internal decline.
  DOS releases any partial reservation, takes the `/NOVXD` stop path at
  `1605h`, and returns the prior startup chain alone. USB stays off in
  Windows. At `1606h` DOS starts eligible controllers afresh, except
  under `/WIN`, when USB stays off. The wrong-target case supplies the
  target decision directly. DOS-side detection via `1605h` DI still
  needs a guest reading. Section 4.4 describes the separate
  `Device_Init` target check.
- On return from a published offer, DOS unlocks and frees only when
  trustworthy evidence covers every controller that could reach the
  reservation. The fixture checks a proven halt, a verified DMA fence
  and trustworthy evidence of no hardware access. A fenced row stays
  out of the DOS fresh start. Missing proof for even one controller
  keeps the block locked and USB off. A duplicate return leaves the
  result of the first return in effect.

## Host run

Ran `make -C tests/win386 check-enh-xms` under WSL with 32-bit GCC 15.2.0
on the working tree based on `bcd24715`. The model passed 402 checks.
All 14 altered copies compiled and failed their expected assertions.
The alterations cover an omitted lock, an unsafe free, stopping on
decline, descriptor bounds and alignment, address and preflight
checks, exit proof, and restart eligibility.

## Emulator readings owed

Under HIMEM alone and under EMM386, read the actual `1605h` allocation
and lock, the returned address against the DMA physical address,
mapping of the offered pages, and whether the Windows loader claimed
XMS before `1605h` or later. At `1606h`, observe normal unlock and
free, release with a verified fence, and a retained lock with USB off
when neither a halt nor a fence can be verified. Compare the startup
chain, controller stop and fresh-start traces on a preflight decline,
including `/WIN`. Read DI before relying on a DOS-side target check.
Guest evidence for the pool rungs is covered by design record 0010,
sections 19.3 and 19.7.
