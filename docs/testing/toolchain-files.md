# Toolchain files: the hashes read again

Copyright (c) 2026 Retro Driver Consortium. Contributors: ages2001 and yeokm1. Licensed under CC BY 4.0 (SPDX-License-Identifier: CC-BY-4.0); see LICENSE-docs.md.

What was read for the part of roadmap task 0.3 that asks for each tool's filename, version, SHA-256 and URL: `docs/build-and-test.md`, "Where each toolchain is fetched", and `tools/README.md`. Host-only; not visible in a guest: a document and file hashes, nothing built and no guest read. Each hash below was computed with `sha256sum` over the file named, on the maintainers' build host, for this record. A free download made to confirm a hash was kept in a folder of its own, outside the repository, and deleted afterwards.

## Read again, the files held

| File | Size (bytes) | SHA-256 computed | Equal to the recorded one |
|---|---|---|---|
| `open-watcom-2_0-c-win-x64.exe` | 128,145,854 | `d4e496c593ef2acbc54d1eaeb31b31d9c62f86e39a09e61ada411ef34feaa01a` | yes, and the same as the SHA-256 the releases page publishes |

The Open Watcom 2 installers for x86 Windows, for DOS and for Linux and the snapshot archive are not held on this host; their values in `tools/README.md` are the ones the releases page publishes, not computed here.

## Fetched again, and not kept

| File | Fetched from | SHA-256 computed | Equal |
|---|---|---|---|
| `nasm-3.02-win64.zip` (641,314 bytes) | https://www.nasm.us/pub/nasm/releasebuilds/3.02/win64/nasm-3.02-win64.zip | `161d0bfaff53c2f9e9f3e69fd0672323ebabafd1268976a5cec11be92a19aee7` | yes: the recorded value, so the address is confirmed |
| `nasm-3.02-0.fc43.x86_64.rpm` (456,032 bytes) | the NASM project's Linux build folder named in `tools/README.md` | `3ec2a05874a16ade98127cfcb0e84b528d38d3bfc87081bd0661c0ff2caf628b` | yes: the recorded value |
| `python-3.14.4-amd64.exe` (30,310,128 bytes) | https://www.python.org/ftp/python/3.14.4/python-3.14.4-amd64.exe | `b571567bd11ea98fd7a2cf85791d2c8557a63b1e04e9d1dae665a275cac87f1b` | yes: the copy Scoop kept for 3.14.4 has the same value |
| `7z2601-x64.msi` (2,002,432 bytes) | the releases page of https://github.com/ip7z/7zip | `a47ea8dcf8bc08e6de474cae77c828e031fa22cb528f6095defffebf11cd02f2` | yes: the copy Scoop kept for 26.01 has the same value |

## Read from the copy Scoop kept

| File | Size (bytes) | SHA-256 computed | Note |
|---|---|---|---|
| `qemu-w64-setup-20260811.exe`, QEMU 11.1.0 | 206,615,928 | `f98a8aeb5f7faea9765b6dee28316c266cd179d80354a2fed8e50176f9a2e59f` | its SHA-512, `5bcf9eed634e8575a37b74f445af41a2fe4106da512d0c30c368301d4c105037fdfab40a5287367a28a957624cddebbc8c07e16c88ab6634f554cdf3d16bf543`, is the value in the file https://qemu.weilnetz.de/w64/2026/qemu-w64-setup-20260811.sha512 beside the installer at https://qemu.weilnetz.de/w64/2026/qemu-w64-setup-20260811.exe; the installer was not downloaded again (206 MB), so the SHA-256 is of the kept copy and the SHA-512 match ties that copy to the published file |
| `86Box-Windows-64-b9001.zip`, 86Box 6.0 | 60,046,519 | `b86722ed547089f095e8875805411f83c76aafd7d318f67286a5a69aecdd7644` | the same value as the hash in Scoop's manifest for it; not fetched again |
| `dosbox-x-vsbuild-win64-2026.07.02-portable.zip`, DOSBox-X | 44,212,235 | `de378313b20246ca91d4643429b81b8ca8f5ecc64839a9dc168da22a1ac49d1f` | the same value as the hash in Scoop's manifest for it; not fetched again |

## What is not recorded, and why

- The Windows 3.1 DDK image is held as the maintainers' own; no download is established, so `tools/README.md` records it by volume and SHA-256 with no URL.
- Open Watcom 2's release page address has no file path: a release tag is not cited in this repository (`AGENTS.md`, "Maintainers decide"), so the files are named by repository, filename, size and SHA-256 and fetched from that repository's releases page.
- The fresh-clone whole build for task 0.3 was recorded later in [build-checks.md](build-checks.md#the-windows-build-from-fresh-local-clones).
