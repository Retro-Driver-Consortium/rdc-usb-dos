# dist

The texts at the root of the download that `scripts/rdcu-dist.py`
assembles (roadmap task 12.10; design record 0048, sections 2 and 10.7).
Their wording is a draft, the maintainers' to approve.

| File | What it is |
|---|---|
| `readme.txt` | The download's `readme.txt`: the short entry guide, what it is, the systems, how to run Setup, the folders and where the manual is |
| `SETTINGS.TXT` | The download's `SETTINGS.TXT`: each switch of the DOS driver with its key of `RDCUSBD.INI` and its default, the keys with no switch, and the switches of Setup and the uninstaller, from `docs/using/dos-driver-switches.md`, `docs/using/dos-settings-file.md` and `src/installer/rdcusetu.c` |

`RDCUCSV.EXE`, the helper Setup's `/COMM` needs beside `RDCUCOMM.DRV`, is
required in the download.
