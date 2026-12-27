# Enhanced-mode input host model

## Task 7.3

The VxD control checks use the linked images' mouse offer code.
Device_Init retains the validated resident alias and generation, and
Prepared leaves the mailbox unbound. The checks simulate Running to
exercise mailbox withdrawal on System VM termination and on system exit.
The control fixture calls the protected-mode C entry on both VMM targets.
It checks CX and DX decoding, AX on success and refusal, registration
only from the System VM while Running, and Disable before admission,
while Running and after teardown. Both exit messages clear the selector,
advance the registration generation and close admission. The altered
copies each fail at the named assertion. The target builds check the
mouse block size at compilation and use the shared DOS offer bounds.
An altered size fails compilation on both targets. The offer cases also
reject overlap, a mouse block outside the resident extent, an incorrect
alias and either missing revocation.
The DOS key and HID models check set-1 translation and DOS-side input.
The enhanced-mode guest rig checks startup and DOS input around the
handover.

Run `make -C tests/win386 check-enh-input` with a host C compiler
that can build and run 32-bit executables. Set `RDCU_CORE` and
`RDCU_CLASS` to the core and class checkouts when they are outside
the usual tools or sibling directories.
The test executable links the shared set-1 translator. `RDCU_TEST_ENH_INPUT`
enables the host fixture. The fixture models the delivery rules from
design record 0010, sections 7, 8, 19.4, 19.8 and 20.8. It links the
Win386 keyboard queue and System VM execution policy and supplies fake
VKD and VMM services.

- Keyboard cases cover global-event forcing after Ready, retention while
  focus is missing, creating or unable to run, whole-sequence queue
  admission, and ordered retry after full and partial VKD acceptance.
  Two sources hold A with a single make. The first release sends no break,
  the second source can repeat A and its release sends the only break.
  Two fake class hosts also report A through the HID adapter. Unplugging
  the sole remaining holder delivers the final break. The removed host
  stops routing events and a replacement makes and breaks A in its slot.
  Clearing the slot before the detach release fails the final-break check.
  Alt+Tab, Ctrl+Esc, Alt+Enter and Ctrl+Alt+Del reach the fake VKD as set-1
  bytes. After partial acceptance, the fixture changes focus between
  events. The remaining bytes stay queued while the new focus VM is
  creating. Ctrl+Pause sends
  the E1 Pause sequence with Ctrl held. Alt+Print Screen sends SysRq,
  including its break after Alt is released. The LED cases
  cover the focus VM's byte at 0417h, the HID core's Num, Caps and Scroll
  LED bits (1, 2 and 4), changed or cleared lock bits, and unrelated
  shift bits.
- Mouse cases cover the System VM callback payload for RDCUMOUS.DRV
  and the separate resident mailbox route for DOS sessions, as chosen
  in questions 148 and 149. Two relative reports await one System VM
  event and deliver their accumulated motion, signed wheel and pan
  after the button change. Disabling the callback discards pending delivery.
  For DOS sessions, the mailbox retains presses in bits 4 to 6 of
  `mb_flags` across a release and clears them on read. Tablet cases
  carry the HID core's normalized 0..65535 positions into the callback
  and mailbox and check the mailbox's absolute flag, midpoint and
  endpoints.
- The callback execution cases retire a registration and recreate it at
  the same selector and offset. An old event cannot call the new
  registration. The fake VMM covers an already protected-mode client,
  entry from V86, failure to establish PM, and recursive delivery
  attempted inside the callback. The V86 case checks save, switch,
  begin, call, end, restore mode and restore frame in that order.
- The input fixture uses the resident block's 168 bytes from
  `src/include/rdcuho.h` and assumes a valid resident extent. The
  enhanced-mode descriptor check before Prepared covers the 16-byte
  layout 1 mailbox,
  missing, short and long sizes, the last legal offset in a segment and
  the first wrapping one, conventional-memory boundaries and a physical
  address above 1 MB.
  Both edges of the offer allow adjacency and reject a one-byte overlap.
  A mailbox inside the block is rejected too.
  A different far pointer to the same physical address still overlaps.
  Rejected descriptors leave the offer phase Pending.
- The DOS session route takes the normalized report into `mb_absx` and
  `mb_absy` and sets bit 0 of `mb_flags`. A relative report can arrive
  before the read without erasing the pending position. The INT 33h
  fixture uses the resident 16-bit CX addition before clamping the
  relative position and accumulates wheel deltas in a byte, matching
  `src/dos/rdcudos.asm` lines 783 to 805. For limits 0 to 32767,
  30000 plus 32000 wraps to a negative word and clamps to zero. Two
  unread wheel deltas of +100 wrap to C8h. With reversed limits of
  100 and 50 on both axes, position zero and delta 20 yield 50 on each
  axis after both signed comparisons. The fixture then consumes
  the absolute flag and rounds each axis into the client's limits,
  skipping a reversed axis. The next relative movement starts at the tablet position,
  and a subsequent tablet report replaces the position again. The press
  latch survives device changes until read, and signed wheel deltas
  survive both transitions and are consumed once.

The initial 32-bit host reading passed 70 checks. All 55 altered
copies compiled and failed their named assertions. They cover reversed
set-1 order, replay of an accepted key, lost wheel or absolute state,
delivery to a retired registration or without PM, recursive nesting,
and queued data surviving disable. The target compiler built each new Win386
policy unit as a 32-bit object. The public 3.0 and 3.1 DDK includes
agree on the VM status bits used by the policy and on the service
operands. For example, the mode switches are `0001008Ah` for PM and
`00010089h` for V86. Those services and VKD still need target adapters
and allowlist checks in a linked test image.

The question 1197 32-bit host reading passed 99 checks.
All 73 altered copies compiled and failed their named assertions.
The target compiler built the mouse and keyboard policy units as 32-bit
objects. The fixture links the bounded producer and mailbox writer and
supplies fake VMM delivery, VMD ownership and offer generations.

- A drag queued while the System VM is lagging reaches the simulated
  Windows callback as a press with its own motion, coalesced motion
  with the button held, then a release with its own motion. An absolute
  tap without hover presses and releases at the new position. Later
  absolute reports at the same button state coalesce to the latest
  position without moving the press. The callback register checks
  verify both current and previous buttons. Failed PM entry leaves the
  drag pending for retry.
- A full 16-transition queue preserves all presses and releases across
  wrap as delivery frees slots and new transitions fill them. Leading
  motion at the already delivered state uses a separate slot. Repeated
  motion at the tail coalesces at capacity. The seventeenth transition
  overflows with and without leading motion. The model checks that
  resynchronization delivers the current net state and the triggering
  report's absolute position, counts one loss and logs one draft line
  without input data.
- The fake Windows call feeds same-state motion and a new button change
  while delivery is active. The callback's report remains stable and
  the later motion and transition are delivered in order. A second call
  feeds enough transitions to overflow during an absolute press. The
  press still carries its own position and the resynchronized release
  leaves the delivered buttons all-up with an empty queue.
  Re-registration clears pending input and delivered buttons, including
  when the old callback completes after replacement.
- Altered copies fail for a button change sent at the previous position,
  queue removal after the callback, a dropped resynchronizing release,
  and completion against a retired registration. Capacity alterations
  also fail when they admit a seventeenth transition, reject the motion
  slot, or miss overflow with all seventeen slots occupied.
- Altered copies with shared button state, a dropped release, overwritten
  motion, skipped resynchronization, missing count or log, and missing
  queue or button reset each fail their named assertion.
- The enhanced-mode offer code leaves a malformed offer Pending and
  keeps the mailbox unbound in Prepared. The transition to Running
  binds it for writes by the current DOS owner for the live generation.
  An altered
  copy that binds in Prepared fails the mailbox lifetime case.
  Revocation closes the route. A later offer using the same address
  rejects the old generation. The writer latches fourth and fifth presses
  in the existing layout.
- The host INT 2Fh `1684h` check reads DDB ID `6D40h` and the PM entry
  declaration from the enhanced-mode assembly. The registration code
  checks System VM registration with function 1 and `CX:DX`, and
  retirement through function 2. The callback register checks cover
  signed motion, wheel and tilt, current and previous button bytes, unsigned absolute coordinates
  and `DI=1`. A separate context case checks the question 149 constraint
  that a DOS INT 33h function `0Ch` handler runs in its own live VM.

The current 32-bit host run passed 164 checks. Each of the 120 altered
copies ran its named case in a fresh process, exited 1 and printed
exactly its named failure. Each named case also passed against the
unaltered build in a fresh process.

- A repeat flood while the focus VM is creating leaves room for the
  key and modifier breaks in order. A refused make's break is discarded.
  After the first make drains, a refused repeat is evicted to admit a
  fresh key. The queued makes and all reserved breaks drain in order.
  HID usages 31h and 32h share set-1 code 2Bh. The remaining usage can
  repeat after the first releases, and the break arrives on the final
  release. The second usage shares the held code even when its press
  follows delivery of the first make.
- Function 2 clears the selector, offset, queued input and delivered
  buttons. A report received after Disable does not enter the queue or
  post an event. A stale event carries the identity captured when it was
  posted. It leaves the replacement event pending even when the numeric
  event number is reused after wrap. A replacement registered during
  client unwind delivers its own report after the old callback returns. The System VM can disable the callback while
  DOS owns the pointer. A DOS caller can neither register nor disable it
  while Windows owns the pointer. System VM teardown retires a live
  registration with input queued and a button down. Its old dispatch is
  rejected before and after replacement. The replacement starts with
  empty input and all buttons up. Disable and teardown during the
  Windows call also leave the registration retired after unwind.
- The enhanced-mode ownership code discards unread input from the
  outgoing route. When Windows gives up ownership with a button down, a System VM
  event delivers the all-buttons-up callback. Dispatch consumes the
  post. A refused PM entry keeps the release owed and waits for a later
  eligibility signal before posting again. The fixture exercises 32
  refusals and then delivers the release while DOS owns the pointer,
  without new mouse input. If a nested event consumes the release post
  during the press callback, unwind posts a fresh event and the release
  is delivered once. Event identities skip zero at rollover so a cancelled
  dispatch stops at the ownership change even across wrap. A stale
  release event cannot run in a newer ownership interval. The current
  event delivers the release before new input, and retiring the
  registration cancels its pending release. On the DOS route, this code
  clears the outgoing mailbox. These cases cover held and released
  buttons without requiring a physical release report.
- The enhanced-mode dispatcher delivers up to four callbacks per
  System VM event. With a callback supplying one new report per delivery, each full event
  returns to the scheduler and posts a continuation for the same
  registration and ownership interval. The final event drains the last
  report without another post. Altered copies reject immediate reposts
  after PM refusal, reuse of zero at rollover, missing rearming on unwind,
  an unbounded event and skipped retirement on teardown.
- Revocation and a later bind at the same address each clear unread
  relative motion, wheel, buttons, absolute coordinates and event latches.
  Both operations preserve the DOS control words and sequence counter.
  Revocation tests observe the cleared pointer and generation separately.
- The unwind checks reject altered copies that skip client-frame
  restoration, skip ending nested execution or restore the frame before
  switching back to V86.
- The simulated hardware interrupt only posts poll work for either
  mouse owner. The event then produces the report and routes it to the
  System VM callback or the owning DOS VM's mailbox.
- Callback tests cover signed word saturation for button edges and
  coalesced motion. The mailbox test covers wheel saturation at -127
  and 127 and sequence rollover from FFh to 00h. A coalesced entry
  delivers relative motion before the absolute position and includes
  wheel and pan once. The layout check compares the C block's size and
  all layout 1 field offsets against the resident assembly declarations.

Both target images linked and passed the import and exact VxD service
lists. The build checks both linked DDB PM slot fixups and resolves
the thunks' near calls to the C entry. For each image an altered
relocation and an altered call displacement fail their own checks.
The live input host of design record 0010, section 22.10 connects VKD
delivery, VMM scheduling and callback execution, VMD ownership and the
RDCUMOUS.DRV endpoint in the Windows 3.1x image; its host model is
described below, and its guest readings are owed.
Scheduling the DOS event handler and deciding whether the resident
provider needs per-VM state are owed by question 149.

The earlier production check rebuilt both Windows 3.x VxDs before and
after the initial test additions with the pinned core, target compiler
and assembler. The build checked the C and assembly layouts, control
model, DDB and service imports. The before/after comparison
used images built with the existing host alteration check skipped
([issue 0018](../issues/0018-hostalt-watcom-pump-overflow-wsl.md)).
Both output pairs matched byte for byte.

Emulator readings are owed on Windows 3.0 and 3.1x using a test-only
delivery build. Read VKD forcing from a real global event, focus changes
and retries, hot-key effects, lock lights and PS/2 coexistence. Read
callback registration, teardown and nested execution, bounded delivery
and continuation under sustained input, queued button changes,
relative motion, wheel and tablet scaling through to the pointer. For
the DOS mailbox and INT 33h route, read switching between relative and
absolute devices, press capture and wheel retention in full-screen and
windowed DOS sessions. Read the mouse-block hand-over and revocation in
the guest.

## Task 7.3, the live input host

`tests/win386/enhinlive.c` links the live input host
(`src/win386/rdcuvinp.c`), the keyboard queue, the System VM producer and
the shared set-1 translator, and supplies fake VKD, VMD and VMM services
(design record 0010, section 22.10). `make -C tests/win386 check-enh-input`
runs it after the contract model.

- Profile and gate: every field of the measured input profile is needed,
  the class pass and the input tick together must fit `CallbackUs`, and the image's all-zero profile
  admits nothing. A closed gate, closed PM admission or a Prepared offer
  queues and schedules nothing. A Prepared offer moves to Running only
  on the published Running phase, once, and a revoked offer is not run.
- Keys: a key asks for the input event and is forced only there, into
  the focus VM, and only while the focus can run. VKD's refusal keeps the
  key, the tick asks again and the retry forces the unaccepted suffix.
  Two keyboards holding A give one make and one break. Ctrl and Alt from
  two keyboards with Delete reach VKD as one ordered sequence.
- Lock lights: the focus VM's shift byte is read on the profile's period
  in the input event only, and the change is given to the keyboards on
  the next tick, in the NT indicator bits. A blocked focus VM is not read.
- Pointer: a Windows-owned report posts one System VM priority event
  whose reference is the post's ID. The callback gets the press with its
  motion at the registered address, then the release. The wheel counts
  only with its flag; a tablet position and buttons two and five pass.
  An entry from V86 switches to PM before nesting and back to V86 before
  the frame is restored. A DOS owner's reports go to the mailbox without a
  callback, and no owner posts nothing.
- Ownership, retry and slots: leaving Windows with a button held posts
  the release to the System VM, and the delivered event cannot run again.
  A post VMM does not schedule waits for the next eligibility signal,
  which the input event gives. A reused slot cancels its older unentered
  event and refuses that event's reference.
- Close cancels the pending input event and only the priority events not
  yet entered, drops the queued keys, and nothing is delivered after it.
- The client register helper fills the callback registers' low words and
  keeps the high words. The control block helpers read dwords zero and one.

`enhinalt.py` also holds the service wrappers of `src/win386/rdcuvmm.asm`
and the driver's registration, Disable and callback to the register use
`VDAG31.TXT` gives.

The 32-bit host run passed 74 checks of the live
host model and 164 of the contract model. Each of the 33 live altered
copies and the 120 contract altered copies failed its named case in a
fresh process, and each case passed against the unaltered build. The
18 altered copies of the wrappers, the thunk routing, the bindings and the driver were each refused by
their named rule. The same run first needed the offer size of the pinned
settings count in the model: the layout constant `RDHO_V4_SIZE` is
copied into the model's header, and the two cases at the offer's end
follow `RDHO_SIZE`.
