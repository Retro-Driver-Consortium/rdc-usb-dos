# rdc-usb-core's pin moved to 7b54ca0, the option -wcd303 taken out: host-only

Design record 0002, section 4.41 (roadmap question 521, settled; the pin move decided under the maintainers' standing instruction). **Host-only: the executable code is byte for byte the same; the core commit the DOS tool reports changes, and its new value was not read in a guest. No guest was run** (below). The whole build, with its model tests and checks, was run.

## What changed in the core

`git diff 8184ce3 7b54ca0` over `src/include`, `src/common`, `src/uhci`, `src/ohci`, `src/ehci` and `src/xhci-interim`: `dmapool.c` (`PoolAlloc`, `PoolFree`) and `usbenum.c` (`DevAlloc`), 12 lines added: a comment and `(void)Hc;` in each. Nothing else of those folders changed (the same range changed documents, scripts and tests of rdc-usb-core, not built here).

## The build

`scripts\build.ps1 -Target src` with Open Watcom 2 and NASM, rdc-usb-core at `7b54ca02d135c7948bfaebc1867ae0c9457986a1`, rdc-usb-class-drivers at `a049a7f3b3d92fc0c969ee62ad112ef460218515` (a clone at that commit; the checkout's `dev` is later), `-wcd303` in neither script; it finished with exit 0. The checks at the end of its log, each 0 failures: the text, settings and lists checks, `rwmodel` 114, `ar32` 102,236, `ar16` 9,136, `check-api` 215 names with 0 differences, `shellvec` 19,808, `insttest` 405 and `tooltest` 213 checks; the altered copies of `bmalter` (56) and `rwalter` (9) each failed as they must. The counts of the other suites were not compared one by one with `dos-host-pins-8184ce3.md`.

| Output | Bytes | SHA-256 |
|---|---|---|
| `RDCUDOS.SYS` | 31,248 | `48aeda6e41d78d427023dac120af76503b1fb2812e1149b7ecb0f729e9eb328a` |
| `RDCUCORE.BIN` | 218,992 | `10eee650ca830f4e7fae6f377b8c7ff19ce1695b39419999e768ffb3b0fdee51` |
| test build's `RDCUCORE.BIN` | 219,536 | `27b1e7169f133b378ae16e09d959d0533cb7dc9c99033c72f5b06c9fe4faa947` |
| `RDCUCD.SYS` | 966 | `fc1c6059ff2a06c0812628b5f221babcf992cc71d0555a5466d35abb50ac16dc` |
| `RDCUMOUS.DRV` | 2,598 | `f50ddebc0264c69b6095d55b688b584cde47b4c088fb06028e2d5b28e2b7ea9d` |
| `RDCUWHL.EXE` | 7,690 | `2172797e8dd363b891c7ef98f79a5f2124c6997f0ff3c4fb4fc69d7ca00e8ce0` |
| `RDCUINS.EXE` | 72,430 | `3bc6b052f13ef9e88942c25677d140bc2673e912c31ea2aa3b8ecf8961587f7a` |
| `RDCUUNI.EXE` | 68,384 | `0a46f432e2f1b42a2e45ccbda826b78b46af040dc75a21f50cf3617485bca615` |
| `RDCUINFO.EXE` | 49,574 | `f2939ed9a41c48dce97e367e3fd1367f2be0024a2f7937e697a2e74504ab7fe5` |
| test build's `TOOLTEST.EXE` | 148,968 | `61ac53a7895ba33666ecad4c555898f521be32b34a082d1fe0363ca5ab45c26f` |

## Against the pin before

The images of `dos-host-pins-8184ce3.md` were built on an earlier `dev` (`RDCUCORE.BIN` `26188e84ba1731937c7ab183b948a37fe6e633cb7eaa9e512d5d95f2e51f5838`, the test build's `957d0bb33142bff25375ccde20825449f61a2db89ea105835e80cd5ba1545f3d`); the same record's tree merged with a later `dev` gave `3621dc23c0efdbaf9168fc9e80321e50756ec5dc185123156d47b2eb0e61220b` and `11cc813b422394e44f688b46e4fb1d1bc20e73e1128b5cda25ce3690b6cb745c`, of the sizes 218,992 and 219,536 as here. The outputs of that last build were compared byte for byte (`cmp`) with these: `RDCUCORE.BIN` and the test build's each differ in 20 bytes, at offsets 218,260 to 218,279 and 218,800 to 218,819 (0-based), and the 20 bytes there are this build's core commit (`7b54ca02...`) where the other holds `8184ce3c...`. That is `RDCU_CORE_COMMIT`, which `scripts\build.ps1` writes into `rdcuver.h` from `src\dos\core.commit` for the interface's information call (`src/dos/rdcuapid.c` line 61). `RDCUDOS.SYS` (both builds' copies), `RDCUCD.SYS`, `RDCUMOUS.DRV`, `RDCUWHL.EXE`, `RDCUINS.EXE`, `RDCUUNI.EXE` and `RDCUINFO.EXE` are byte for byte the same; `TOOLTEST.EXE` differs (it carries the build folder's path in its strings, as the record before has it; the rest of it was not compared). The unmerged build of the record before was not rebuilt here.

## Why no guest

The only difference of source is `(void)Hc;`, a statement with no effect, and the images are the same but the 20 bytes of the commit stamp. The one thing a guest could show is the commit the DOS tool's information view prints from the stamp (`src/dostools/rdcufmt.c` line 231); that is the same formatting code, held by `tooltest` (213 checks, 0 failures), and the new commit's printing was not read in a guest. The readings of `dos-host-pins-8184ce3.md` stand for the same code. Not read: any guest, MS-DOS 6.22 and FreeDOS 1.4 both included; the Linux build (`scripts/build.sh` has the option taken out as `scripts/build.ps1` has, not run).
