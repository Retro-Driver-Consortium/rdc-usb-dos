# tools

Toolchains and third-party utilities used to build and test. Everything here except this file is git-ignored. A build that finds its kit or checkout here when the variable is not set uses `watcom` (Open Watcom 2's tree), `nasm` (`nasm.exe`; `nasm` for the Linux build), `rdc-usb-core` and `rdc-usb-function-drivers` (checkouts, only read); a folder may be a link to an existing one. Which part builds with which toolchain is in `docs/build-and-test.md`.

The Windows and Linux source builds use these optional settings for the
Win386 service operand check. Each setting names the include directory
holding the public DDK headers. An unset or empty setting uses the
corresponding repository-relative directory.

| Setting | Fallback |
|---|---|
| `RDCU_WIN30_DDK` | `tools/win30ddk/expanded/Vdk1/INCLUDE` |
| `RDCU_WIN31_DDK` | `tools/win31ddk/WIN31/DDK/386/INCLUDE` |

The check always compares the allowlists with the pinned service table.
It also compares with the DDK when the setting is supplied or the fallback
directory exists. A supplied directory must contain the expected headers.

## Files to fetch into this folder

Each SHA-256 was computed with `sha256sum` over the maintainers' copy, unless its row says it is the one the release publishes; each version was read from the file or from what it holds, or, where the row says so, is the release's own name.

| File | Version | Size (bytes) | SHA-256 | Source | Unpacks to |
|---|---|---|---|---|---|
| `win16ddk.iso` | Windows 3.1 DDK (its `WIN31\DDK` folder: `286`, `386`, `MULTIMED`, `MINIDRIV`, `DOCUMENT`, `SAMPLES`), with Visual C++ 1.51 (Japanese) and 1.52c (US) in its `VISUALC` folder (volume `WIN16DDK`); for reading only, no build uses it | 483,975,168 | `1d8ee1917880c6ea5ea7f77e8075dfa864fe0872abb0d0cde45b0e9d00e5e523` | No Microsoft download established; the maintainers' copy came as a WinWorld archive (its note names http://www.winworldpc.com) | Not unpacked |
| `open-watcom-2_0-c-win-x64.exe` | Open Watcom 2, the build of https://github.com/open-watcom/open-watcom-v2 made from its commit `384387dcd4e58e7ad0f447fc2d89678274f1e810`, the installer for a 64-bit Windows host. The pinned build (D32; maintainers: "I used this build of open watcom"); no upstream tag is cited (D38) | 128,145,854 | `d4e496c593ef2acbc54d1eaeb31b31d9c62f86e39a09e61ada411ef34feaa01a`, as the release publishes it | Fetched from the releases page of https://github.com/open-watcom/open-watcom-v2, the build of the commit named | An installed tree |
| `open-watcom-2_0-c-win-x86.exe` | The same release, the installer for a 32-bit Windows host | 127,958,462 | `d9d9a8478c5aa1136dc6949e3fde205d7e41c083f8d98abea9df01c3f21ea851`, as the release publishes it | As above | An installed tree |
| `open-watcom-2_0-c-linux-x64` | The same release, the installer for a 64-bit Linux host, the host WINUSB's `src/build.sh` runs on (its `binl64`; `docs/roadmap.md`, question 10) | 129,104,061 | `9d9d823c2ee040a38484ad74ad4a594e904672184e4e8fff84b3bac7090c9f6c`, as the release publishes it | As above | An installed tree |
| `open-watcom-2_0-c-dos.exe` | The same release, the installer for a DOS host | 127,878,470 | `21acc705be9fb04057c8f4ccddcfec659e3ea2aa3a6be463473c222b87a530d1`, as the release publishes it | As above | An installed tree |
| `ow-snapshot.tar.xz` | The same release, as one archive of the whole tree | 150,225,124 | `89e90b7544cf3ea4a38124ec4c104a5027f31101405d7115c3f833daa465bb48`, as the release publishes it | As above | The tree, every host's binaries |
| `nasm-3.02-win64.zip` | NASM 3.02, for a 64-bit Windows host; held by the maintainers, and pinned at 3.02 (`docs/roadmap.md`, question 37) | 641,314 | `161d0bfaff53c2f9e9f3e69fd0672323ebabafd1268976a5cec11be92a19aee7` | https://www.nasm.us/pub/nasm/releasebuilds/3.02/win64/nasm-3.02-win64.zip; fetched from there again, same SHA-256 (`docs/testing/toolchain-files.md`) | `tools/nasm`: its folder `nasm-3.02` holds `nasm.exe`, `ndisasm.exe` and `LICENSE`, unpacked there |
| `nasm-3.02-0.fc43.x86_64.rpm` | NASM 3.02, the NASM project's own build for a 64-bit Linux host (an RPM for Fedora 43), for the Linux build (`docs/roadmap.md`, task 0.12; design record 0005, question 3); its `usr/bin/nasm` (1,857,376 bytes, SHA-256 `dc7ccb5acebb072f1cc4fe8fd4ba47997de595434aa01a540eabc5e4543372fb`) is the one used, unpacked from the RPM and its cpio payload with 7-Zip, not installed | 456,032 | `3ec2a05874a16ade98127cfcb0e84b528d38d3bfc87081bd0661c0ff2caf628b` | https://www.nasm.us/pub/nasm/releasebuilds/3.02/linux/ | Not installed; run for the Linux build (record 0005, question 3; `docs/testing/build-checks.md`) |
| `python-3.14.4-amd64.exe` | Python 3.14.4, the 64-bit Windows installer (`python --version` on the build host) | 30,310,128 | `b571567bd11ea98fd7a2cf85791d2c8557a63b1e04e9d1dae665a275cac87f1b` | https://www.python.org/ftp/python/3.14.4/python-3.14.4-amd64.exe; the copy Scoop kept and a copy fetched again have this SHA-256 | Installed, on `PATH` |
| `qemu-w64-setup-20260811.exe` | QEMU 11.1.0, the 64-bit Windows installer (`qemu-system-i386 --version`), installed with Scoop | 206,615,928 | `f98a8aeb5f7faea9765b6dee28316c266cd179d80354a2fed8e50176f9a2e59f`; SHA-512 `5bcf9eed634e8575a37b74f445af41a2fe4106da512d0c30c368301d4c105037fdfab40a5287367a28a957624cddebbc8c07e16c88ab6634f554cdf3d16bf543`, which is the one published beside it | https://qemu.weilnetz.de/w64/2026/qemu-w64-setup-20260811.exe; its SHA-512 file is at the same address ending `.sha512`; the copy Scoop kept has that SHA-512; not fetched again | On `PATH` |
| `7z2601-x64.msi` | 7-Zip 26.01, the 64-bit Windows package (`7z`), installed with Scoop | 2,002,432 | `a47ea8dcf8bc08e6de474cae77c828e031fa22cb528f6095defffebf11cd02f2` | The releases page of https://github.com/ip7z/7zip (project page https://www.7-zip.org/); the copy Scoop kept and a copy fetched again have this SHA-256 | Installed, on `PATH` |
| `86Box-Windows-64-b9001.zip` | 86Box 6.0, the 64-bit Windows build, installed with Scoop | 60,046,519 | `b86722ed547089f095e8875805411f83c76aafd7d318f67286a5a69aecdd7644` | The releases page of https://github.com/86Box/86Box; the copy Scoop kept, whose manifest lists the same SHA-256; not fetched again | `86Box.exe` |
| `dosbox-x-vsbuild-win64-2026.07.02-portable.zip` | DOSBox-X, the 64-bit Windows portable build, installed with Scoop; its `dosbox-x.exe` is the one hashed below | 44,212,235 | `de378313b20246ca91d4643429b81b8ca8f5ecc64839a9dc168da22a1ac49d1f` | The releases page of https://github.com/joncampbell123/dosbox-x; the copy Scoop kept, whose manifest lists the same SHA-256; not fetched again | `dosbox-x.exe` |

Which of the Open Watcom 2 release's installers the maintainers ran is not stated; the tree installed on their build host has `binnt64`, `binnt` and `binw` and no `binl64` (`docs/build-and-test.md`).

WINUSB's `genserv.py` reads the INC files of the Windows 3.1 DDK to write the VxD service numbers; WINUSB ships the result ready made (`docs/build-and-test.md`), so the DDK is held for reading what Windows 3.x provides.

## Still to fetch

Not on the maintainers' build host:

| Tool | Needed by | Version | Source |
|---|---|---|---|
| `gcc` on a Linux host | WINUSB's host tests | Not chosen; whether it is needed is `docs/roadmap.md`, question 10 | |

When each is fetched, its file, version, size, SHA-256 and source are added to the table above.

## Installed outside this folder

Recorded by version, as read on the maintainers' build host. Python 3, QEMU, 7-Zip, 86Box and DOSBox-X are in the files table above, each with the SHA-256 of the file the installed version came from; for Open Watcom 2 and DOSBox-X's executable, an executable was hashed with `sha256sum`.

| Tool | Version | Read by | Source |
|---|---|---|---|
| Open Watcom 2 | 2.0 beta, 64-bit Windows host build; pinned as the installed snapshot (D32), which is the build of commit `384387dcd4e58e7ad0f447fc2d89678274f1e810` (maintainers; its files above; D38); which of its installers was run is not stated | The banners of `binnt64/wcc386.exe`, `wcc.exe`, `wlink.exe` and `wrc.exe` | https://github.com/open-watcom/open-watcom-v2, its releases page |
| 86Box | 6.0 | The version resource of `86Box.exe` (`86Box --version` prints nothing); its archive is in the files table above | https://86box.net/ |
| DOSBox-X | The release the maintainers have installed, identified by the SHA-256 of its `dosbox-x.exe` (25,511,936 bytes): `cd76d7cd07c3b699be0d3ce05c436471f5fca371aa5f6e9e1a5225101d29d7f8` | `sha256sum dosbox-x.exe` (`dosbox-x --version` prints nothing) | https://dosbox-x.com/ |
