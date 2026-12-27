# The USB Trees on Windows 1, 2 and 3.0 and on DOS, read in QEMU

Design record [0043](../design/0043-usb-tree-windows-1-2-and-dos.md), section 7, and roadmap tasks 5.5-R and 4.9-R. The final readings were single emulator readings on each controller and guest combination. UHCI, EHCI and xHCI were read on all four guest configurations. These readings cover task 5.5-R under D56, and task 4.9-R, the stick taken out with the Tree open included (its section below).

## Build and rigs

A full build, `scripts/build.ps1 -Target all`, exited 0. It used the rdc-usb-core pin `d3d0edf6ee32174c917945015434dc88ed1f86a0` (contract 0.38, design record 0042) and the rdc-usb-function-drivers pin `b0a6d00466df83201af2cb9d6764ef8acffdcc10`. The following SHA-256 values identify the binaries staged for the runs.

| File | SHA-256 |
|---|---|
| `RDCUTR12.EXE` | `246967bbe0831c4700c507202f90d1ce4b26d9b4ab3467de00805a8532b6cb41` |
| `RDCUTRFS.EXE` | `95dc40ea362a5534e3decd24dd78cfb8e4516c27cfd6684efd8b031636d7d839` |
| `RDCUTR16.EXE` | `67a391ccb7c138979e9793adbbd0194bb036c93fc6f921d6720c1979401309e8` |
| `RDCUDOS.SYS` | `b79647b3dc3ada0a3e1aefdcfba8a9c761eca319b8fb8cfbfe76f6040418cd8c` |
| `RDCUCORE.BIN` | `f01c2af3dac9913169d2ee80e9f1ea3089fe99e34b9ef52e4c34e7589f1217e7` |

The guest queue ran `tests/dos-host/tree12run.py` and `tests/dos-host/trfsrun.py` through `leg.ps1`. The rigs ran QEMU with SeaBIOS, a Pentium CPU, 32 MB of RAM, and a qcow2 overlay over each installed base image. The controller models were `piix3-usb-uhci`, `usb-ehci` and `qemu-xhci`. Each of the twelve runs below records in `result.json` the checks and the injected guest-file readbacks. The queue log records the base image and its SHA-256 as measured by `leg.ps1`.

| Guest | Base image | Base SHA-256 |
|---|---|---|
| Windows 2.03 on MS-DOS 6.22 | `dos-win-w203.img` | `2a24993163533c628b652bb9e6ff26401cddbab0cb6665d8eccc9bb56408fd1f` |
| Windows 1.04 on MS-DOS 6.22 with SETVER | `dos-win-w104.img` | `b5d13ed6b87b65d11036f42a5729ec03e41324c9a2d646d7f523f07b2c095de8` |
| MS-DOS 6.22 | `dos622.img` | `1fb2d50e11c7915ff1f8423a4a6888b894bc0007d92e7b87c56560f4b8231e87` |
| FreeDOS 1.4 | `fd14.img` | `4aabb08c0fa67b80e8735541464d987c9ff55fea4babe1d20d4c1a278786c2ec` |

## Final jobs

| Job | Controller | Checks passed | Injected files matched |
|---|---|---|---|
| `dostree-t12-w203-uhci-r9` | UHCI | 30/30 | 14/14 |
| `dostree-t12-w203-ehci-r9` | EHCI | 30/30 | 14/14 |
| `dostree-t12-w203-xhci-r9` | xHCI | 30/30 | 14/14 |
| `dostree-t12-w104-uhci-r9` | UHCI | 32/32 | 14/14 |
| `dostree-t12-w104-ehci-r9` | EHCI | 32/32 | 14/14 |
| `dostree-t12-w104-xhci-r9` | xHCI | 32/32 | 14/14 |
| `dostree-trfs-622-uhci-r9` | UHCI | 41/41 | 13/13 |
| `dostree-trfs-622-ehci-r9` | EHCI | 41/41 | 13/13 |
| `dostree-trfs-622-xhci-r9` | xHCI | 41/41 | 13/13 |
| `dostree-trfs-fd14-uhci-r9` | UHCI | 41/41 | 13/13 |
| `dostree-trfs-fd14-ehci-r9` | EHCI | 41/41 | 13/13 |
| `dostree-trfs-fd14-xhci-r9` | xHCI | 41/41 | 13/13 |

The guest queue and QEMU both exited 0 for all twelve jobs. The guest-file readbacks matched the staged hashes above for the driver, the core and the Tree used in each of the twelve jobs.

## Windows 2.03 and Windows 1.04

The rig booted MS-DOS 6.22 with a USB keyboard on the controller. For Windows 1.04 it ran `SETVER WIN100.BIN 3.40` and restarted. The DOS driver loaded again after the restart. In both Windows versions the rig plugged the emulated USB stick in at the DOS prompt, where it received `D:`. The Tree opened from the `run=` entry in `WIN.INI`. The rig selected the stick, saved `TREE1.TXT`, confirmed Safe removal, and saved `TREE2.TXT`. It then unplugged the stick through QMP, confirmed that the stick had gone, closed the Tree, and ended Windows. On UHCI and EHCI the rig used the driver log. On xHCI it checked that `TREE3.TXT`, saved after the unplug, still listed the xHCI controller and no longer listed the stick; the screendump shows the keyboard still there. MS-DOS returned to its prompt.

The reports read back from the guest showed interface 0.8, core contract 0.38, the controller serving, one USB keyboard, and the decoded descriptors and driver log. `TREE1.TXT` listed the 31 MB disk with 512-byte sectors, an MBR and a FAT16 partition labelled `RDCUTREE` at `D:`. `TREE2.TXT` still listed the connected stick, marked safe to remove, and no longer reported its drive letter. The file placed on the stick before the run read back unchanged.

## Full-screen DOS Tree

The rig used the PS/2 keyboard for the full-screen Tree. The emulated stick was plugged in at the DOS prompt and received `D:`. The rig read the tree and the stick's details and descriptors, folded and unfolded the controller's branch, opened the log and saved `RDCUTREE.TXT`. The report read back with the serving controller, disk and FAT16 partition at `D:`, decoded descriptors and log. The rig confirmed safe removal and read the stick's new state in the tree. It then left with Q and ran the Tree again with `/50` and `/M`, returning to the prompt after each run. The file placed on the stick read back unchanged. The DOS rig left the stopped stick attached during those final reads.

An earlier MS-DOS 6.22 UHCI reading (`dostree-trfs-622-uhci-r2`, `11-the-answer-of-safe-removal.png`, SHA-256 `bbe9d8a28325626361daa6443f0c19880746c9d82bd2b8669931c238c5fb0fce`) showed the question box's title still visible above the answer box. The fix in `RDCUTRFS.EXE` (`650972aa`) makes the answer cover the question. The final captures show the answer with a single Safe removal title.

The DOS rig also has a `trfs-mouse` leg. It selects QEMU's PS/2 mouse and loads CuteMouse for INT 33h. The leg clicks the controller row to select it, clicks again to fold and unfold the branch, clicks the details pane to give it the keyboard, and quits with Q. A single QEMU emulator reading (job `q-dosnext15-trfs-mouse-msdos622-uhci-r2`, MS-DOS 6.22 on UHCI, exit 0, 18 of 18 checks passed) read it: the stick started selected, a click moved the selection to the controller, a second click folded the branch and another unfolded it, a click in the details pane gave it the keyboard (Down then left the controller selected), and Q returned to the prompt. The FreeDOS 1.4 reading, also over UHCI with CuteMouse (job `q-dosnext15-trfs-mouse-fd14-uhci-r1`, exit 0), passed the same 18 checks. The FreeDOS reading (job `q-dosnext15-trfs-mouse-fd14-uhci-r1`, exit 0) passed the same 18 checks.

### The stick taken out with the Tree open

Single QEMU emulator readings of `RDCUTRFS.EXE` on MS-DOS 6.22 and FreeDOS 1.4 (jobs `q-dosnext13-trfs-<system>-<controller>-r2`, built at core `e2e4f52f` and function drivers `b0a6d004`). After the safe removal the rig took the stick out through QEMU's monitor with the Tree open and checked that the driver logged the device removed, that the stick's row was gone on the Tree's own refresh and again after R, that the controller stayed listed and that the Tree kept running. Over UHCI and EHCI on both systems all 46 checks passed. Over xHCI on both systems 45 of 46 passed, with every Tree check passing: the one failure was the rig's wait for the log line `usbnt: device N: removed`, which the xHCI path does not print (the unplug showed as `slot N: device removed`); the wait was widened and the xHCI readings were rerun (`q-dosnext13-trfs-fd14-xhci-r3` and `q-dosnext13-trfs-msdos622-xhci-r3`, same builds) and passed 46 of 46 checks on both systems, exit 0.

## xHCI attempts

The first xHCI attempts were `dostree-trfs-622-xhci-r3`, `dostree-trfs-fd14-xhci-r3`, `dostree-t12-w203-xhci-r3` and `dostree-t12-w104-xhci-r3`. All four ran the DOS tree scenario at the earlier pin `768da719`. Each showed an xHCI controller but no enumerated stick, drive letter or saved report (8 of 11 checks passed per job).

At `d3d0edf6` the xHCI core includes the root-port start for contract-only hosts described in rdc-usb-core design record 0075 (`xhciAdaptRootPortsStart`, `src/xhci/xhci_adapt.c:1640`). At that pin all four xHCI jobs read the stick at D: and the safe-to-remove state. Both Windows jobs also read the tree after unplug.

No real machine was read. A Windows run on FreeDOS is outside these configurations. Windows 2.03 with a USB mouse on xHCI was not read (see [issue 0004](../issues/0004-windows-2-stops-on-xhci-with-usb-mouse-at-boot.md)). The full-screen DOS readings stop at the safe-to-remove state and do not exercise unplugging the stick while that Tree is open.

## Windows 3.0 Tree on MS-DOS 6.22

The single QEMU run `dostree-t16-w3x-uhci-r9b` used `treerun.py`, UHCI and Windows 3.0 in real mode (`WIN /R`) on `dos-win-w30.img` (SHA-256 `c392e6ff735373b9462fb5fac9d512bfd1648b2346b14c92c2bb77a897ae180b`). The rig recorded 30/30 checks and `TREETEST.EXE` passed 126/126 checks. `RDCUTR16.EXE` as rebuilt on the shared views of design record 0043 was read in a guest. The Tree saved reports before and after safe removal, and the stick disappeared from the tree after unplug.

The first attempt, `dostree-t16-w3x-uhci-r9`, used `dos-win-w31.img` and passed 25 of 30 checks: the Tree listed the stick and the keyboard, but `treerun.py` still looked for the device names and the removal line of the earlier core pin. `treerun.py` now matches the class and ID in the tree and the core's `removed` line by device number, as `tree12run.py` does. The rerun, `dostree-t16-w3x-uhci-r9b`, used it on the Windows 3.0 real-mode base.

## Key screendumps

Each filename is relative to the run folder for the named job. The SHA-256 values are over the PNG files. Run results, PNGs and the complete PNG hash list are kept with the test evidence outside the repository.

### Windows 2.03 on MS-DOS 6.22

`dostree-t12-w203-uhci-r9`, `dostree-t12-w203-ehci-r9` and `dostree-t12-w203-xhci-r9`.

| PNG | What it shows | UHCI SHA-256 | EHCI SHA-256 | xHCI SHA-256 |
|---|---|---|---|---|
| `02-windows-started-the-tree.png` | USB Tree (RDC) after Windows starts, with the stick already chosen. The next capture is identical on UHCI and EHCI. On xHCI the read count changes. | `4fda38b607b8ae84e0cd6de4002da9cb4a1a65eb229ef2cbb6a90e1d11aed980` | `68bff58bb155586ce38740d79cf48386fe593c04a8d4bc44bdef2c1189b3f9bf` | `97c1151a4b5dffde03a790389078c51a482a4f929fc6339b393a214ef8d48fe7` |
| `03-the-stick-chosen-its-details.png` | The selected stick and its details, including vendor and product IDs and drive letter D:. | `4fda38b607b8ae84e0cd6de4002da9cb4a1a65eb229ef2cbb6a90e1d11aed980` | `68bff58bb155586ce38740d79cf48386fe593c04a8d4bc44bdef2c1189b3f9bf` | `04d5bca773530cce3a6be58f01b546145fc057ad171f2bcf2840744cf50b7287` |
| `04-the-save-dialog-first.png` | Save report opens with RDCUTREE.TXT in the filename field before TREE1.TXT is entered. | `0f44e32e1e78b409de1eef8a0ed91e7519e9ecbcec159438fba1d6e7aee493e8` | `2b8117eb26803c23040e768b9b2fb65e3002e94b1cbc9571dcc6ba6190d41c2e` | `ee200c89ca24486e3c5a972f8f7443a636314d25f7faeb0d968ca441bcb2156b` |
| `07-the-question-of-safe-removal.png` | The Safe removal question asks whether to prepare the device and says its files must be closed. | `1dc36ddff16ed6ce963f97ba059f7ca02ab8f5172f4929dca8bd44fb2076d81b` | `8767f3be37be21b9f8e84e1e736470dc2106c8286f77841bcc4f057358ca7b9a` | `16da8af4a037f1c92cc20435f577ca23b610873cdb42e9e5122ac04b29679a53` |
| `08-the-answer-of-safe-removal.png` | The Safe removal answer says the device can now be removed safely, with an OK button. | `52ac34da40d9c9a3924eccd2447bc77c30e631e608a0e2da1161357e9a578e13` | `921ad5f135493859137a5256828b98bbba8b59524c5d188268c07869423b3e77` | `e698257184f0b26a623af4860647ff06dc4f3e80a5269b80a5756690a0e223c8` |
| `09-the-tree-after-safe-removal.png` | The connected stick remains selected and its details show safe to remove. | `35cedeeee012625bcb805eb55205738d49e0aceb748ad90faee9975558e96641` | `6ee5f3108a814546fcd9edc5d4def2843bb35b130217deeccc06d5b722d0911f` | `be84eb6c4e48e14543aff853078db49277c7a18d1a4429d73f0dbc47532b093e` |
| `10-the-save-dialog-second.png` | Save report opens again before TREE2.TXT is entered. | `92c94dfd2bde3fd8668f5a117b705e3dc774726028209b78e1f7085d1a4b2f9a` | `68f91483ce88a3c3b79e2e16460e0a62037473b3d0ad8ae5bc80e80fb4bdc376` | `37c20cb29710246b2dbfe583366514324f1757328cbebed19c85d9ac6de39392` |
| `13-the-tree-after-the-stick-went.png` | After QMP unplug, the stick is gone from the controller branch and the USB keyboard remains. | `e0e0a3c332246d883de954818e749d5718a913122278efb5205d7e929850825a` | `6cc60da0d798ee1c0bdc7131d1e3f2e94a7f56050e7cecbdc6f22ce71a5c78ad` | `98c75486d357c2a7e85bef9e8ae2f4741dff922085ef7d0ca5518486ba1e88a8` |
| `15-the-box-that-ends-windows.png` (xHCI `18-the-box-that-ends-windows.png`) | MS-DOS Executive shows the End Session confirmation. | `4d65565f4c27082c04380d4ff9703a49a8261bc8cdae642ce7ee6ec94e6c9c1f` | `4d65565f4c27082c04380d4ff9703a49a8261bc8cdae642ce7ee6ec94e6c9c1f` | `4d65565f4c27082c04380d4ff9703a49a8261bc8cdae642ce7ee6ec94e6c9c1f` |
| `16-after-Windows.png` (xHCI `19-after-Windows.png`) | The MS-DOS prompt is back after ending the Windows session. | `fac50873bdd8451b6ea5e4da38a696a6c8f27fdd714898c3198da77ce1f00963` | `fac50873bdd8451b6ea5e4da38a696a6c8f27fdd714898c3198da77ce1f00963` | `fac50873bdd8451b6ea5e4da38a696a6c8f27fdd714898c3198da77ce1f00963` |

### Windows 1.04 on MS-DOS 6.22 with SETVER

`dostree-t12-w104-uhci-r9`, `dostree-t12-w104-ehci-r9` and `dostree-t12-w104-xhci-r9`.

| PNG | What it shows | UHCI SHA-256 | EHCI SHA-256 | xHCI SHA-256 |
|---|---|---|---|---|
| `02-SETVER-answer.png` | SETVER confirms that the version table was updated for WIN100.BIN and that the change takes effect on restart. | `5a928bb86f4c9d107c061736c46b965a6a53cbb0911674f2bda8388f20cd910d` | `0a7cb045f92fa5794b2d3ab187f9e7a1a79548830cf92dfa37929e3d131932da` | `9b4ca0d2d8fd41e55a6eaf63065a94b65fdc0d6205856e26007db220fee344e9` |
| `04-windows-started-the-tree.png` | USB Tree (RDC) after Windows starts, with the stick already chosen. The next capture is identical on UHCI and EHCI and xHCI. | `5cc0648792af1852d6320b32109a4b6c2c0dba5c4748a5cd54152c41b3550c26` | `4048e427c86b0385b26594d19175842eaef06347051ffea31cbacd16393a08c7` | `f6cf15322f8f7c9c5c0b97eccdf6900ffe4af8834f9be48994142ab2eb82ab39` |
| `05-the-stick-chosen-its-details.png` | The selected stick and its details, including vendor and product IDs and drive letter D:. | `5cc0648792af1852d6320b32109a4b6c2c0dba5c4748a5cd54152c41b3550c26` | `4048e427c86b0385b26594d19175842eaef06347051ffea31cbacd16393a08c7` | `f6cf15322f8f7c9c5c0b97eccdf6900ffe4af8834f9be48994142ab2eb82ab39` |
| `06-the-save-dialog-first.png` | Save report opens with RDCUTREE.TXT in the filename field before TREE1.TXT is entered. | `20fae874415b29fa7a62f4f75a8bc61d6ee48762c814d6071ee8a247f96deaf4` | `fb2e81eccc1ef76b1e3a0c3765702aac59b323cec07a932382a98702448d6c36` | `8f29b587466e603c14fba83eaca2383942f0272fe9fd5f8a6a41382d094819ed` |
| `09-the-question-of-safe-removal.png` | The Safe removal question asks whether to prepare the device and says its files must be closed. | `17f1e3f6805e877698aaab45280bf063ee59c80df7990ec29bc7401dd88fb59e` | `fc4dd70322296f00593d52afc403e7c78da94fb31e174b6e06da9b1270cc653c` | `5b7fad66890e42d0542a869f18e7ea5a7e72e38795a728306669b5a370375782` |
| `10-the-answer-of-safe-removal.png` | The Ok box says Device 2 can now be removed safely. | `01330d72e26efc8582d3c3befb358dd5edbf5d2e88502ae6d80134b92363a51f` | `831485512a797c95089028fe3bcdf013604b54002f8c868fcf120934c5baa45e` | `e3f06bba170ebba2d30fe4f114da8491240558ecb05ff5be2a21b70333e42ba5` |
| `11-the-tree-after-safe-removal.png` | The connected stick remains selected and its details show safe to remove. | `7aba449954c9cdb5002d877350252ec1f0a6426e0e33ddc358ba38b096f53b0a` | `a3ddb4fb9c58b3e80a349f4e45c58d85d6364abeadbf38d5fc2c7ddb316bfe57` | `a02f3d63819b1679d15e9c03517b3d422ddc6a1587c14350006a3627dc3016de` |
| `12-the-save-dialog-second.png` | Save report opens again before TREE2.TXT is entered. | `ebe3ae9c61a483bbb8a08ad5fd802c60a83bdd62da1a37f1f64234a37448d1a5` | `aa6eb4485a76eb4a04a330339442d185b32d6ccbc8db557173721d858397768a` | `233d91786a038f2b506528af235282e92328cf07a6f68ed1037a550122080f17` |
| `15-the-tree-after-the-stick-went.png` | After QMP unplug, the stick is gone from the controller branch and the USB keyboard remains. | `29b3c9dce756870849ed9204d9e7b4043131b9331a5d619f69d3bce61c727307` | `b1d94179d5bf076129b7959e36fad0c6db8ce1ce89891d5723accd625d45156f` | `3c799fe6c07745f270cf93844dc4aed8c24cd1488f660fc989c20176721999f9` |
| `18-the-box-that-ends-windows.png` (xHCI `21-the-box-that-ends-windows.png`) | MS-DOS Executive shows the End Session confirmation. | `59db6a40c4e5e9dacf60b0ca31d1a3037e18579d000b8d25c33df3b3f885ddf3` | `59db6a40c4e5e9dacf60b0ca31d1a3037e18579d000b8d25c33df3b3f885ddf3` | `59db6a40c4e5e9dacf60b0ca31d1a3037e18579d000b8d25c33df3b3f885ddf3` |
| `19-after-Windows.png` (xHCI `22-after-Windows.png`) | The MS-DOS prompt is back after ending the Windows session. | `fac50873bdd8451b6ea5e4da38a696a6c8f27fdd714898c3198da77ce1f00963` | `fac50873bdd8451b6ea5e4da38a696a6c8f27fdd714898c3198da77ce1f00963` | `fac50873bdd8451b6ea5e4da38a696a6c8f27fdd714898c3198da77ce1f00963` |

### MS-DOS 6.22

`dostree-trfs-622-uhci-r9`, `dostree-trfs-622-ehci-r9` and `dostree-trfs-622-xhci-r9`.

| PNG | What it shows | UHCI SHA-256 | EHCI SHA-256 | xHCI SHA-256 |
|---|---|---|---|---|
| `02-the-tree.png` | The full-screen Tree shows the USB controller and its stick. | `8f6349c27f5ed45f10cd8bdb821eefdcefb6a612b289b546b2df52512127255e` | `a582fafad2f038b001d5188b2ef77ce8ddb8bde6ad00f8ed790148facb9ee819` | `d7b19a1a441cd9261d3ac73ae3aa2d02b78bd2b031c9d238b4fda98f4e1fbcec` |
| `03-the-stick-chosen-its-details.png` | The selected stick shows its IDs and drive letter D: in the details pane. | `210cf4d1488a07f0b9bb2e3b00351d73a05c74d5d37727d81147c0e60feb1eb3` | `01a7bdea794bda0d176d00e0612692b2a078416e6df1bb660e8b2f84ab3885dd` | `3fa20275352ca37d1195636452146f2dfb4c5892b738743ba526f360e376155f` |
| `04-the-stick-s-descriptors.png` | The details pane is scrolled into the decoded descriptors. | `f090408baf51b2125d87d82ef361758ea3c5fcabb11fdb32bfb609b50780bd0c` | `0ae5c158ad4c2c9da027e16c6a994fcf9a9c992d2f6c8983237973dc78fbe4ac` | `9f460b43f6096223ec7d66398ec1fc8e2359831627009f660f6814223ff581bd` |
| `05-the-controller-s-branch-folded.png` | The controller has a [+] mark and the stick row is hidden. | `12f5f799bb46fab38edef7045ab3b7bfaa8d43ea7d03aa5110c954b51be9504f` | `1f025429cc72650e091a7a218c31965e6cd1f6a9bbeacac3be09ec5614efb43a` | `e5309784a5f3ad9242bbad33488ef822794af358934f26cda2420be442124e9c` |
| `06-the-controller-s-branch-unfolded.png` | The stick row returns beneath the controller. | `3607754713578f607cc21b3c090e97867260feab620d889672681d831a910093` | `38310b816792719a2982eafa0169574526073e0b15effb8dea6a77ae07940271` | `bdf8705428fa32db6465e187b7ceb3a9f47d61879bff9b11784dc82eeccf24ba` |
| `07-the-log.png` | The right pane shows the DOS driver's log lines. | `0d09b9fd2dd6bf36af2492be71af7b86c4a3d72bf6ae58bd039bc225545add35` | `0777c4b1f2615d824d0d2e985e6b6531a92db45f16189813634c609c076086d8` | `4b8ffab07c0e6784ba9809f4d72f38d688e0218d6415b1566392b0b287f7e519` |
| `08-the-name-asked.png` | The last row prompts for a report filename with RDCUTREE.TXT as the default. | `90cd1c5983b70db1a25b4c00e4fcdf731ce2bf672c37efe801b53205f5eab308` | `bb46ba7f015e69f8117c2c983253a61160f1224f06118905dd43d3efc4ce9315` | `a82ecd4646424d3c8a533d246b171505ac5314882c97340eb5f824280b2fbb76` |
| `10-the-question-of-safe-removal.png` | The Safe removal box asks whether to prepare the selected device for removal. | `10549b93bb107ec69e5c94d56c1e5536cb66e12a10a136dc1e49afd2f8d2f87e` | `dece1f04de0212232145e75610a2e036e6110b4d5f0f86779f58f6c1d3830d5b` | `2bd3f5a7b27e2ea61fe38a785cc34367f3e6894d11f0864b7fd210f6931e858f` |
| `11-the-answer-of-safe-removal.png` | The replacement box has one Safe removal title and says Device 1 can now be removed safely. | `e074bb670d2b9f84129eb93b080c67e24ca13ff2843569e9583a9bece3efb174` | `a6450d1c2dc073e760bf28623bd88bc5e1f12b147d78ec2f15266be1fc265251` | `3377d0c3c99eb1b7366411ab1a14dd7302807b35f1a95c63e4d0e37fa2554799` |
| `12-the-tree-after-safe-removal.png` | The stick is still attached and its details show safe to remove. | `c6f092c35133f3fecd5ea36f1bd6490e47c76313a817b81412747ecd5ee6f1c9` | `1cf1cfd3356aca79a56dd61a6cc9f29c87ec0f495c6110411238c9658a09dd65` | `075883a9ea74838924e4236432f6a69bcd4816dc8a3e133aa5029fef79b69c4b` |
| `14-RDCUTRFS-50.png` | The Tree uses 50 rows, with the key legend on the last row. | `15fd36d74c7e087d7e7453704fd8d6515db1cfb13c70f525488bf5ccd180359c` | `cf9774edd148a3ffef85ba062d5b26ef1fc9616fd47263ea4a0437856076d2fa` | `152a0836737a36f22c6e224a4011a730de06045708d8a007ebb1744a739d6d5f` |
| `16-RDCUTRFS-M.png` | The monochrome Tree shows the selected stick in reverse video and its safe-to-remove state. | `c218ab108654620afae64679a71feed9a1d7c7213789ec9e53524ba53909cede` | `9f5d798134e91d42e34b55df247dac5ede2f0e5a6f1c929df37460859eab193b` | `e16e03cefbfec3cad2cd99f8a1d254827b61309707c7297f71b33efbf5f830a4` |

### FreeDOS 1.4

`dostree-trfs-fd14-uhci-r9`, `dostree-trfs-fd14-ehci-r9` and `dostree-trfs-fd14-xhci-r9`.

| PNG | What it shows | UHCI SHA-256 | EHCI SHA-256 | xHCI SHA-256 |
|---|---|---|---|---|
| `02-the-tree.png` | The full-screen Tree shows the USB controller and its stick. | `8f6349c27f5ed45f10cd8bdb821eefdcefb6a612b289b546b2df52512127255e` | `a582fafad2f038b001d5188b2ef77ce8ddb8bde6ad00f8ed790148facb9ee819` | `d7b19a1a441cd9261d3ac73ae3aa2d02b78bd2b031c9d238b4fda98f4e1fbcec` |
| `03-the-stick-chosen-its-details.png` | The selected stick shows its IDs and drive letter D: in the details pane. | `210cf4d1488a07f0b9bb2e3b00351d73a05c74d5d37727d81147c0e60feb1eb3` | `01a7bdea794bda0d176d00e0612692b2a078416e6df1bb660e8b2f84ab3885dd` | `3fa20275352ca37d1195636452146f2dfb4c5892b738743ba526f360e376155f` |
| `04-the-stick-s-descriptors.png` | The details pane is scrolled into the decoded descriptors. | `f090408baf51b2125d87d82ef361758ea3c5fcabb11fdb32bfb609b50780bd0c` | `0ae5c158ad4c2c9da027e16c6a994fcf9a9c992d2f6c8983237973dc78fbe4ac` | `9f460b43f6096223ec7d66398ec1fc8e2359831627009f660f6814223ff581bd` |
| `05-the-controller-s-branch-folded.png` | The controller has a [+] mark and the stick row is hidden. | `12f5f799bb46fab38edef7045ab3b7bfaa8d43ea7d03aa5110c954b51be9504f` | `1f025429cc72650e091a7a218c31965e6cd1f6a9bbeacac3be09ec5614efb43a` | `e5309784a5f3ad9242bbad33488ef822794af358934f26cda2420be442124e9c` |
| `06-the-controller-s-branch-unfolded.png` | The stick row returns beneath the controller. | `3607754713578f607cc21b3c090e97867260feab620d889672681d831a910093` | `38310b816792719a2982eafa0169574526073e0b15effb8dea6a77ae07940271` | `bdf8705428fa32db6465e187b7ceb3a9f47d61879bff9b11784dc82eeccf24ba` |
| `07-the-log.png` | The right pane shows the DOS driver's log lines. | `e937e0234bcacd50fcf32acd3cde8c48cc143dd560f707412355ef4e946fd0a8` | `685b1e2585bfe7b11aee90310db0d262af738723f83c348e4e5e5e0288ea7919` | `5ac2cac31d2e994df99b139da9680efc33c624c85d6eecf467f03ee57e99819d` |
| `08-the-name-asked.png` | The last row prompts for a report filename with RDCUTREE.TXT as the default. | `f2bb2fd6e3aca9d0cc71e3272fa1b18d367f2d4a49ed681a8932e2b9a38301b7` | `31aa1b0879c16c6c4dd89a47c5de8b6f3f11109121a3734e497750776d069288` | `a9a53b5ee747ee2304f16cf0870513bdc1e571e9b1f182bb0f1d38826bde1845` |
| `10-the-question-of-safe-removal.png` | The Safe removal box asks whether to prepare the selected device for removal. | `10549b93bb107ec69e5c94d56c1e5536cb66e12a10a136dc1e49afd2f8d2f87e` | `dece1f04de0212232145e75610a2e036e6110b4d5f0f86779f58f6c1d3830d5b` | `2bd3f5a7b27e2ea61fe38a785cc34367f3e6894d11f0864b7fd210f6931e858f` |
| `11-the-answer-of-safe-removal.png` | The replacement box has one Safe removal title and says Device 1 can now be removed safely. | `e074bb670d2b9f84129eb93b080c67e24ca13ff2843569e9583a9bece3efb174` | `a6450d1c2dc073e760bf28623bd88bc5e1f12b147d78ec2f15266be1fc265251` | `3377d0c3c99eb1b7366411ab1a14dd7302807b35f1a95c63e4d0e37fa2554799` |
| `12-the-tree-after-safe-removal.png` | The stick is still attached and its details show safe to remove. | `c6f092c35133f3fecd5ea36f1bd6490e47c76313a817b81412747ecd5ee6f1c9` | `1cf1cfd3356aca79a56dd61a6cc9f29c87ec0f495c6110411238c9658a09dd65` | `075883a9ea74838924e4236432f6a69bcd4816dc8a3e133aa5029fef79b69c4b` |
| `14-RDCUTRFS-50.png` | The Tree uses 50 rows, with the key legend on the last row. | `15fd36d74c7e087d7e7453704fd8d6515db1cfb13c70f525488bf5ccd180359c` | `cf9774edd148a3ffef85ba062d5b26ef1fc9616fd47263ea4a0437856076d2fa` | `152a0836737a36f22c6e224a4011a730de06045708d8a007ebb1744a739d6d5f` |
| `16-RDCUTRFS-M.png` | The monochrome Tree shows the selected stick in reverse video and its safe-to-remove state. | `c218ab108654620afae64679a71feed9a1d7c7213789ec9e53524ba53909cede` | `9f5d798134e91d42e34b55df247dac5ede2f0e5a6f1c929df37460859eab193b` | `e16e03cefbfec3cad2cd99f8a1d254827b61309707c7297f71b33efbf5f830a4` |

### Windows 3.0 on MS-DOS 6.22

`dostree-t16-w3x-uhci-r9b`.

| PNG | What it shows | UHCI SHA-256 |
|---|---|---|
| `02-TREETEST-EXE-at-the-prompt.png` | TREETEST.EXE reports 126 checks and 0 failures. | `005a1d7fb40a2806aaad5ff861eb77ff41fcb69917df80dd4e21e5b14d23ea9a` |
| `08-the-tree-after-safe-removal.png` | The connected stick is marked safe to remove. | `c030112026c1195557b5d089083a462ce3b501a8c465ecc5729a919cfdfad4ec` |
| `11-the-tree-after-the-stick-went.png` | After unplug, the keyboard remains under the controller. | `97e8bd37c72ffe896542492f329fbecfcdf1e0f9009be175416d5ff12ef891e2` |
