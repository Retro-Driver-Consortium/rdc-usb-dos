# external

Local mirrors of reference source consulted by this project. Everything here except this file is git-ignored; record below where each mirror is fetched from. No mirror is kept here yet.

## Source projects

| Project | As read | Source | Mirror |
|---|---|---|---|
| WINUSB | 1.2, commit `931b07fed072d1234be0c9c70c0760d43a746722` | https://github.com/ages2001/WINUSB | None here. The earlier comparison read a maintainer's local clone |

To check a clone: `git -C <clone> checkout --detach 931b07fed072d1234be0c9c70c0760d43a746722`, then `git -C <clone> rev-parse HEAD` gives the commit above. No upstream tag is cited (D38). WINUSB is read again after its next update (D1; task 0.10), and this table is brought up to date with `docs/legal-provenance.md`, "The sources".

WINUSB's code arrives into the tree only as `docs/legal-provenance.md` records it (D3); a mirror here is for reading. Its release binaries, tracked in its `bin` folder, are also the other DOS USB driver of the test plan's case of task 1.11 (`docs/testing/test-plan.md`); they are run from the mirror, never copied into the tree.

## The shared repositories

rdc-usb-core and rdc-usb-function-drivers are embedded as task 0.6 says: as sibling checkouts beside this repository for now, and as git submodules once they are pushed to the remote (D26). They are not mirrors. rdc-usb-core is under the Mozilla Public License 2.0 (its `LICENSE`; D24).
