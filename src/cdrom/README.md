# cdrom

The CD device for MSCDEX, a thin front end that calls into the DOS driver (roadmap task 3.6; design record 0011, section 5). The folder name is proposed (`docs/architecture.md`, "The layout").

| File | What it is | From |
|---|---|---|
| `rdcucd.asm` | `RDCUCD.SYS`, the character device `RDCUCD01` that MSCDEX and SHSUCDX open: IOCTL input 0 answered in place, every other request header handed to `RDCUDOS.SYS` by `RDCU_FN_CDREQ` on the multiplex id found at INIT among `C0h` to `FFh` (its public block checked, a driver standing aside refused); at INIT the CD drives found (`RDCU_FN_INFO`'s `cd_drives`, read only where the answer holds it) and the units made, `/N:n` (1 to 8) or the drives found, at least one. Assembled by NASM (`-f bin`, `-I src/include/`) by both builds into `out\dos` | Adapted from WINUSB 1.2's `src/dos/wincd.asm`, its USB build (`-DPKG_USB`) |

WINUSB 1.2 is read at commit `931b07fed072d1234be0c9c70c0760d43a746722`. Every line of `wincd.asm` is placed in `scripts/arrival/dos-ranges.json`, kept here or left out with its class and place (WINDISK's build, `WINCD.SYS`, is not USB, D4), and `scripts/arrival/dosranges.py check` held what is kept to WINUSB's line by line until design record 0041 kept that map as provenance only; `docs/legal-provenance.md` has its row. Its messages are drafts (the maintainers' wording, `AGENTS.md`).
