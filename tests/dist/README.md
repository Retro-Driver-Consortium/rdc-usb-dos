# Download host test

The host test of `scripts/rdcu-dist.py` (roadmap task 12.10; design record
0048, sections 2, 10.7 and 10.8).

| Files | Purpose |
|---|---|
| `disttest.py` | Fake build, core checkout and RDCUQUAL output; the download built and checked, the archive reproduced, and altered trees and builds that must each fail |

Run from the root of a clone, with git on the path:

```
python -I -B tests/dist/disttest.py
```

It works in a temporary folder and removes it; `--keep DIR` works in a new
folder `DIR` and keeps it. Exit 0 when every case comes out as expected.
