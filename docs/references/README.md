# references

Specifications and other third-party documents are not tracked. This file records where to fetch each one: filename, version, SHA-256, URL.

## Specifications and data sheets

| File | Document | SHA-256 | URL | Read for |
|---|---|---|---|---|
| `8254.pdf` | Intel 8254 Programmable Interval Timer data sheet, order number 231164-005, 21 pages | `e5397a387d24fff21c8b531a320251f89b103274bbce0c057a654873e494d726` | https://www.scs.stanford.edu/10wi-cs140/pintos/specs/8254.pdf | Design record 0002, sections 1 and 4.20: Mode 2 and Mode 3, Figures 12, 17, 18 and 22, "Operation Common to All Modes" |
| `inter61c.zip` | Ralf Brown's Interrupt List, release 61, part C (`INTERRUP.L` holds INT 2Fh) | `d7a059a1700c765adb9d4bf9dbe6289621aca6ff09c0583192764ee47e2b690a` | http://www.cs.cmu.edu/~ralf/interrupt-list/inter61c.zip | Design record 0002, section 4.9.1: INT 2Fh `AX=4A10h` `BX=0007h` and `AX=4A11h` `BX=0003h` and `0004h`, SMARTDRV's wrapper of block devices |
| `ntfs.h` | Linux 6.12, commit `adc218676eef25575469234709c2d87185ca223a`, `fs/ntfs3/ntfs.h` | `fee7befcc1e63a30b778ff205098215aa78b5cb90560253e79f53d5f49fc8178` | https://raw.githubusercontent.com/torvalds/linux/adc218676eef25575469234709c2d87185ca223a/fs/ntfs3/ntfs.h | Design record 0002, section 4.37: NTFS's boot sector |
| `exfat_raw.h` | Linux 6.12, commit `adc218676eef25575469234709c2d87185ca223a`, `fs/exfat/exfat_raw.h` | `7a4c61f297f62e1d849c92436e17929b3e688e30e2324518d363325e4d863bea` | https://raw.githubusercontent.com/torvalds/linux/adc218676eef25575469234709c2d87185ca223a/fs/exfat/exfat_raw.h | Design record 0002, section 4.37: exFAT's boot sector |
| `xfs_format.h` | Linux 6.12, commit `adc218676eef25575469234709c2d87185ca223a`, `fs/xfs/libxfs/xfs_format.h` | `3141a9cc3ecea14d9f3ac9a6ee2300d1fc120bb11bc211527ac1066c34b98423` | https://raw.githubusercontent.com/torvalds/linux/adc218676eef25575469234709c2d87185ca223a/fs/xfs/libxfs/xfs_format.h | Design record 0002, section 4.37: XFS |
| `ext4.h` | Linux 6.12, commit `adc218676eef25575469234709c2d87185ca223a`, `fs/ext4/ext4.h` | `3a3cdc0439c0c828176bd9f6bc5f25b041f273de29ee0b53c3970716052f114e` | https://raw.githubusercontent.com/torvalds/linux/adc218676eef25575469234709c2d87185ca223a/fs/ext4/ext4.h | Design record 0002, section 4.37: ext |
| `magic.h` | Linux 6.12, commit `adc218676eef25575469234709c2d87185ca223a`, `include/uapi/linux/magic.h` | `e9db5b4791371c03a4f9be955417bb7814987bfae032ad86bd27003d2df8796e` | https://raw.githubusercontent.com/torvalds/linux/adc218676eef25575469234709c2d87185ca223a/include/uapi/linux/magic.h | Design record 0002, section 4.37: ext, F2FS, HPFS and ReiserFS |
| `f2fs_fs.h` | Linux 6.12, commit `adc218676eef25575469234709c2d87185ca223a`, `include/linux/f2fs_fs.h` | `aad056be69369a893c1ed1a00a32976947b7112df9de874bac02337516ffa7f2` | https://raw.githubusercontent.com/torvalds/linux/adc218676eef25575469234709c2d87185ca223a/include/linux/f2fs_fs.h | Design record 0002, section 4.37: F2FS |
| `hfs.h` | Linux 6.12, commit `adc218676eef25575469234709c2d87185ca223a`, `fs/hfs/hfs.h` | `6c740f771ef1d73c1db3101273fa7daff98bfa7dbfa42244e96d25d6ffdb1c43` | https://raw.githubusercontent.com/torvalds/linux/adc218676eef25575469234709c2d87185ca223a/fs/hfs/hfs.h | Design record 0002, section 4.37: HFS |
| `swap.h` | Linux 6.12, commit `adc218676eef25575469234709c2d87185ca223a`, `include/linux/swap.h` | `b077df860231041f83a6ca2ef8bde2d1cec492a126d2d10cd6ab4458b35866b8` | https://raw.githubusercontent.com/torvalds/linux/adc218676eef25575469234709c2d87185ca223a/include/linux/swap.h | Design record 0002, section 4.37: Linux swap |
| `hpfs.h` | Linux 6.12, commit `adc218676eef25575469234709c2d87185ca223a`, `fs/hpfs/hpfs.h` | `18a414eb904ce083b8c10cd242b9d91ee490299ba227ffc78df49ab7469a9ff1` | https://raw.githubusercontent.com/torvalds/linux/adc218676eef25575469234709c2d87185ca223a/fs/hpfs/hpfs.h | Design record 0002, section 4.37: HPFS |
| `jfs_superblock.h` | Linux 6.12, commit `adc218676eef25575469234709c2d87185ca223a`, `fs/jfs/jfs_superblock.h` | `d00d54dc8894c774d14cfce9aa6798bb2dabb2bd614a6cac290035af8b57fd60` | https://raw.githubusercontent.com/torvalds/linux/adc218676eef25575469234709c2d87185ca223a/fs/jfs/jfs_superblock.h | Design record 0002, section 4.37: JFS |
| `jfs_filsys.h` | Linux 6.12, commit `adc218676eef25575469234709c2d87185ca223a`, `fs/jfs/jfs_filsys.h` | `6c11fe125bd5582418cb1bd36e074f03e9461a93057c628461060077b7d24e06` | https://raw.githubusercontent.com/torvalds/linux/adc218676eef25575469234709c2d87185ca223a/fs/jfs/jfs_filsys.h | Design record 0002, section 4.37: JFS |
| `btrfs_tree.h` | Linux 6.12, commit `adc218676eef25575469234709c2d87185ca223a`, `include/uapi/linux/btrfs_tree.h` | `287aad41cb197e7b910f4af5a4c29230f26e3b0b4e6e336fb20a471a52ac7d00` | https://raw.githubusercontent.com/torvalds/linux/adc218676eef25575469234709c2d87185ca223a/include/uapi/linux/btrfs_tree.h | Design record 0002, section 4.37: Btrfs |
| `reiserfs.h` | Linux 6.12, commit `adc218676eef25575469234709c2d87185ca223a`, `fs/reiserfs/reiserfs.h` | `bd3421eb7a559701507b958268b090507d8d21082f5ec8442e7af13c108c9d28` | https://raw.githubusercontent.com/torvalds/linux/adc218676eef25575469234709c2d87185ca223a/fs/reiserfs/reiserfs.h | Design record 0002, section 4.37: ReiserFS |
| `Resilient File System (ReFS).asciidoc` | libyal's libfsrefs, commit `9c5573d6e2128659273898e164ac8182a80b963e`, `documentation` | `da01e4302fde9696b1a66ff783bee5a86b50b6f5424a109eeced706730af1692` | https://raw.githubusercontent.com/libyal/libfsrefs/9c5573d6e2128659273898e164ac8182a80b963e/documentation/Resilient%20File%20System%20(ReFS).asciidoc | Design record 0002, section 4.37: ReFS |
| `BitLocker Drive Encryption (BDE) format.asciidoc` | libyal's libbde, commit `4343f149fd37dbae30a832fac5571a97f471d579`, `documentation` | `685e4aac85cb44b821cae354ba36a6fc6af9a3bffb87f5758104dc82d108a250` | https://raw.githubusercontent.com/libyal/libbde/4343f149fd37dbae30a832fac5571a97f471d579/documentation/BitLocker%20Drive%20Encryption%20(BDE)%20format.asciidoc | Design record 0002, section 4.37: BitLocker, and NTFS's fields |
| `fs.h` | FreeBSD, commit `5c0715d55ed577eeb71078490d2c14df9fd98746`, `sys/ufs/ffs/fs.h` | `977d6f15bac9eeccb6512a31d479af91a588bf331ca2f718d1e1c8cfdc70aea1` | https://raw.githubusercontent.com/freebsd/freebsd-src/5c0715d55ed577eeb71078490d2c14df9fd98746/sys/ufs/ffs/fs.h | Design record 0002, section 4.37: UFS1 and UFS2 |
| `on-disk-format.pdf` | LUKS1 On-Disk Format Specification, cryptsetup commit `cc4134118846a6b0acaa73a51debaaa2d5d175b2` | `76be8a3fa9546056d4ed8933efe2550b8c0f79014655450b93525821e520138b` | https://gitlab.com/cryptsetup/cryptsetup/-/raw/cc4134118846a6b0acaa73a51debaaa2d5d175b2/docs/on-disk-format.pdf | Design record 0002, section 4.37: LUKS 1 |
| `on-disk-format-luks2.pdf` | LUKS2 On-Disk Format Specification, the same commit | `4a9093ae569ea1b012dfef9c2ed4a84b4bddd917ce9bec0810561e2a2dd412fe` | https://gitlab.com/cryptsetup/cryptsetup/-/raw/cc4134118846a6b0acaa73a51debaaa2d5d175b2/docs/on-disk-format-luks2.pdf | Design record 0002, section 4.37: LUKS 2 |
| `Apple-File-System-Reference.pdf` | Apple File System Reference, as served (the SHA-256 says which) | `74c3db584971aea2b11549ca25799ead824e1bd8994e94cd3f8665ce5aea79cc` | https://developer.apple.com/support/downloads/Apple-File-System-Reference.pdf | Design record 0002, section 4.37: APFS |
| `tn1150.html` | Apple, Technical Note TN1150, HFS Plus Volume Format, as served | `fd1ca22de7ec38c044bcc726b5bc14b5b0ee63f1b242039f8bc4f3728e247cb5` | https://developer.apple.com/library/archive/technotes/tn/tn1150.html | Design record 0002, section 4.37: HFS+ and HFSX |
| `ECMA-119.pdf` | ECMA-119, 4th edition | `b0babe7d869b0ca3e42bc1c8eb1c72de38ec7386dc257fc97addaaea3cc30d23` | https://ecma-international.org/wp-content/uploads/ECMA-119_4th_edition_june_2019.pdf | Design record 0002, section 4.37: ISO 9660 |
| `ECMA-167.pdf` | ECMA-167, 3rd edition | `6efe0f591e21da2b17288076b2653dc616800bdc94f83e74acba9279c84c34b7` | https://ecma-international.org/wp-content/uploads/ECMA-167_3rd_edition_june_1997.pdf | Design record 0002, section 4.37: UDF |
| `edd.h` | Linux, commit `ffc253263a1375a65fa6c9f62a893e9767fbebfa`, `include/uapi/linux/edd.h` | `f2dca3a78a905a3c80ba254f46b26e3cebc30e2e5682c518c4fe2dcb38389d23` | https://raw.githubusercontent.com/torvalds/linux/ffc253263a1375a65fa6c9f62a893e9767fbebfa/include/uapi/linux/edd.h | Design record 0008, section 10.6: the device parameter table of INT 13h `48h`, its host bus type and interface path |

To check a copy: `sha256sum <file>`, or `certutil -hashfile <file> SHA256`.

## Install media

The install images of each system, kept by the maintainers outside the tree and never tracked (`AGENTS.md`, "Third-party material and provenance"). The test plan ([testing/test-plan.md](../testing/test-plan.md)) says what each is read for, and a test record names the image a system was installed from. What is still to be obtained is listed in the test plan, "Not yet available".

The media of Windows 95 OSR2 (its CD image `windows95b.iso` and its 3.5-inch floppy set), Windows 98 Second Edition and Windows ME, which carry MS-DOS 7.x and 8.0 (D13), are recorded with their SHA-256 in rdc-usb-windows's `docs/references/README.md`, "Install media", and are not repeated here.

Held by the maintainers and not in that record:

| File | System | SHA-256 | URL |
|---|---|---|---|
| `DSKA0001_dos5_1.img` | MS-DOS 5.0, 720 KB set, disk 1 of 3 (its `README.1ST` names "MS-DOS version 5.0") | `e3b9b38aaafb98c6eba9bdade4d36eeb2ae43a0cfa72588e1c0728a001a90f72` | The maintainers' own media |
| `DSKA0002_dos5_2.img` | The same set, disk 2 | `4960c09a0f4df89c593aa12aaf1b7f94ab0d9ff969bae9372b5413d3d646bc24` | The maintainers' own media |
| `DSKA0003_dos5_3.img` | The same set, disk 3 | `7102fb209d0c6c4d131e7422f7f3b7d60ede3e02d0e89d87cf8828cb955bcac9` | The maintainers' own media |
| `dos5-single.img` | MS-DOS 5.00 on one 1.44 MB image: its `COMMAND.COM` reads "Version 5.00", and it carries `IO.SYS`, `MSDOS.SYS` and `SETUP.EXE`; whether it is a complete install set is to be checked | `aee0352bdff858fce34cf01150c8a74658d7a4e332aff1a2cf40d108b17a9949` | The maintainers' own media |

### Installed systems, not install media

An archive of an installed system is not install media; it is recorded so that a test record can name it.

| File | What it holds | SHA-256 |
|---|---|---|
| `fresh dos622 and win311 installation.zip` | A disk's files: MS-DOS 6.22 (its `DOS\COMMAND.COM` reads "Version 6.22") and Windows for Workgroups 3.11 (its `WINDOWS\WINVER.EXE` reads "Windows for Workgroups Version 3.11") | `ece56d9265794a68d094c6a1fe99c037bf1ac6e3660da88e492ab1b8a7906032` |

## Programs the tests run

Third-party programs the test plan runs beside the drivers here, held by the maintainers and never tracked or carried in a release.

| File | What it is | SHA-256 | Read for |
|---|---|---|---|
| `DOSUSB.COM` | DOSUSB, held as version 2.0 (by the name of its folder), with `USBDISK.SYS`, `DEVLOAD.COM` and its tools | `9b237931b80590554b0633149c25069cc22f9a624753bee4af0218793b705bbf` | Another DOS USB driver beside this one (task 1.11) |
| `USBHOSTS.COM` | One of a set of DOS USB programs held together (`USBMOUSE.COM`, `USBKEYB.COM`, `USBDRIVE.COM`, `USBHUB.COM` and others), with their `USBAPI.DOC`; name and version not yet read | `3fe2dc7c8d943b5f7088f2cf10d5557f785ce5945eb0b9f93f868e0018904f85` | The same |
| `JEMMEX.EXE` | JEMMEX, held as version 5.78 (by the name of its folder) | `051a1aa5761e89a7142fc66ac57cb2ce72d050d73ab25e93d73edaae026bb654` | An XMS driver other than `HIMEM.SYS`, as WINUSB names it (M, "1. Requirements") |
| `JEMM386.EXE` | JEMM386, from the same folder | `28984dc9422a2f4d1d090e7ca0af2e918007f0a3fce9db3bedf4f630d49526a7` | An EMM386 in its place, with an XMS driver |
| `HIMEMX.EXE` | HIMEMX, version not yet read | `139e699f7f70064fb23876c85a2f7d68fb0530a572685f8f254817b68d6b7019` | An XMS driver other than `HIMEM.SYS`, as WINUSB names it |
| `JemmB_v587.zip` | Jemm 5.87's binary package (its programs print `v5.87`), from the releases of https://github.com/Baron-von-Riedesel/Jemm | `2584e43d02b5ebfaecd1ecd734a8b79ebef37b7df54e211190aa29e6b469f073` | Design record 0018, P3: its `JEMM386.EXE` (`14ad3b0886ab1f400bb1d4e748070d54cc4ec9088f14c2a79f58cba282b2ce1e`) and `JEMMEX.EXE` (`b9b9f7a5236973b386506dde69aef13c626deec74f0dc596ca465e5f083e7db7`) under the driver (`docs/testing/dos-host-edges.md`) |

WINUSB 1.2's own binaries, the other DOS USB driver the roadmap names for task 1.11, are run from a mirror of its repository (`external/README.md`).
