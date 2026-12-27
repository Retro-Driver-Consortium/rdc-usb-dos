# win386

The 386 enhanced mode driver for Windows 3.x (roadmap Phase 7).
`rdcuent.asm` supplies the static DDB, control entry and version call for
both links. The common control dispatch lives in `src/vxd`.
`rdcuvkbd.c` and `rdcuvmou.c` hold the keyboard queue and the System VM
callback policy. `rdcuvinp.c` is the live input host and `rdcuvinb.c` its
VMM, VKD and VMD bindings (design record 0010, section 22.10). `rdcuvtim.c` is
Windows 3.0's clock, in that image alone (section 6.2). `rdcupsn.c` is the test-only probe of a second start.
`rdcuvsnd.c` and `rdcuvsnd.h` are the optional sound and MIDI part (design
record 0035, section 15), `rdcuvsnc.c` its binding of the audio and MIDI
classes.
`rdcubtb.asm` is `RDCUBTB.386`, the VxD with device id 3D34h of that bridge
([record 0054](../../docs/design/0054-bluetooth-stack-bridge.md)); `build-win386.py --bt` builds it.
