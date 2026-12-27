"""Build and run the enhanced input contract models and their altered copies.

enhkbmodel.c holds the keyboard queue, the System VM callback and the DOS
mailbox to their contracts. enhinlive.c holds the live input host of the poll
diagnostic link (src/win386/rdcuvinp.c) to fake VKD, VMD and VMM services.
The service wrappers of src/win386/rdcuvmm.asm and RDCUMOUS.DRV's endpoint
are held to the register use VDAG31.TXT gives (record 0010, section 22.10).
"""

import argparse
import os
import re
from pathlib import Path
import subprocess


MODEL = Path(__file__).resolve().with_name("enhkbmodel.c")
ROOT = MODEL.parents[2]
HID_ADAPTER = ROOT / "src/adapt/rdcuhdsg.c"
KEYBOARD = ROOT / "src/win386/rdcuvkbd.c"
MOUSE_EXEC = ROOT / "src/win386/rdcuvmou.c"
DDB = ROOT / "src/win386/rdcuent.asm"
LIVE_MODEL = MODEL.with_name("enhinlive.c")
LIVE_HOST = ROOT / "src/win386/rdcuvinp.c"
KEYS = ROOT / "src/common/rdcukey.c"
VMM_ASM = ROOT / "src/win386/rdcuvmm.asm"
MOUSE_DRV = ROOT / "src/mouse/rdcumous.asm"
BINDING = ROOT / "src/win386/rdcuvinb.c"
SPEED = ROOT / "src/common/rdcuspd.c"
CLASS_MODEL = MODEL.with_name("clsmod.c")
CLASS_BINDING = ROOT / "src/vxd/rdcuvcls.c"
ROUTE_MODEL = MODEL.with_name("pswmod.c")
ROUTING = ROOT / "src/vxd/rdcuvpsw.c"
MOUSE_LAYOUT = ROOT / "src/dos/rdcures.inc"
FORCE_FOCUS = "    for (accepted = 0; accepted < keys->queued; ++accepted)"
LED_BITS = ("    return (u8)(((bios_shift >> 5) & 1) | (((bios_shift >> 6) & 1) << 1) |\n"
            "                (((bios_shift >> 4) & 1) << 2));")

ALTERATIONS = (
    ("deliver-retired", "return mouse->selector && mouse->generation == generation;",
     "return (void)generation, mouse->selector != 0;",
     "test_callback_execution",
     "retired event cannot call a replacement registration"),
    ("skip-pm-switch", "        exec->set_pm(client);", "        (void)client;",
     "test_nested_callback",
     "one PM callback and no recursive nested execution"),
    ("assume-pm-switch", "if (in_pm && rdcu_vmouse_current(mouse, generation))",
     "if (rdcu_vmouse_current(mouse, generation))", "test_callback_execution",
     "failed PM transition preserves V86 frame and makes no call"),
    ("skip-frame-restore", "    exec->restore(client);", "    (void)client;",
     "test_callback_execution",
     "V86 callback switches before nesting and restores mode before frame"),
    ("skip-nest-end", "        exec->end(client);", "        (void)client;",
     "test_callback_execution",
     "already PM callback never changes execution mode"),
    ("reverse-mode-and-frame-restore",
     "    if (from_v86 && in_pm)\n        exec->set_v86(client);\n    exec->restore(client);",
     "    exec->restore(client);\n    if (from_v86 && in_pm)\n        exec->set_v86(client);",
     "test_callback_execution",
     "V86 callback switches before nesting and restores mode before frame"),
    ("nested-reentry", "if (mouse->active || !rdcu_vmouse_current(mouse, generation))",
     "if (!rdcu_vmouse_current(mouse, generation))",
     "test_nested_callback",
     "one PM callback and no recursive nested execution"),
    ("discard-queued-keys", '    for (i = 0; i < count; ++i)\n        keys->bytes',
     '    keys->queued = 0;\n    for (i = 0; i < count; ++i)\n        keys->bytes',
     'test_keys', 'ready input still waits for the global event'),
    ("ignore-ready", "return ready && focus &&", "return (void)ready, focus &&",
     "test_keys",
     "held until Ready"),
    ("allow-creating", "(VM_CREATING | VM_NOT_EXECUTABLE)", "VM_NOT_EXECUTABLE",
     "test_keys",
     "held while focus is creating"),
    ("allow-blocked", "(VM_CREATING | VM_NOT_EXECUTABLE)", "VM_CREATING",
     "test_keys",
     "held while focus cannot execute"),
    ("drop-full-retry", "    if (!accepted)\n        return;", "    if (!accepted)\n        accepted = keys->queued;",
     "test_keys",
     "VKD full retains all bytes"),
    ("replay-prefix", "    left = keys->queued - accepted;", "    accepted = 0;\n    left = keys->queued;",
     "test_keys",
     "exact set-1 bytes after retry"),
    ("reverse-keys", "        keys->bytes[keys->queued++] = bytes[i];",
     "        keys->bytes[keys->queued++] = bytes[count - i - 1];",
     "test_keys",
     "exact set-1 bytes after retry"),
    ("split-key", '            if (!*held && !key_room(keys, 2 * count))\n                return;',
     '            if (!*held && !key_room(keys, 2 * count)) {\n                if (keys->queued < keys->capacity) keys->bytes[keys->queued++] = bytes[0];\n                return;\n            }',
     'test_keys', 'full queue drops the whole key'),
    ("drop-hotkey", FORCE_FOCUS,
     "    if (keys->queued > 1 && keys->bytes[0] == 0x38 && keys->bytes[1] == 0x0f)\n"
     "        return;\n" + FORCE_FOCUS,
     "test_hotkeys",
     "VKD may accept a hot-key make before overflow"),
    ("force-several-at-once", "force(focus, keys->bytes + accepted, 1)",
     "force(focus, keys->bytes + accepted, keys->queued - accepted)",
     'test_keys', 'VKD short accept retains suffix'),
    ("force-without-focus", "force(focus, keys->bytes + accepted, 1)",
     "force(0, keys->bytes + accepted, 1)",
     'test_hotkeys', 'VKD receives hot-key bytes in order'),
    ("read-wrong-shift-byte", 'leds = rdcu_vkbd_leds(low_memory[0x417]);',
     'leds = rdcu_vkbd_leds(low_memory[0x416]);',
     'test_leds', 'focus VM Caps and Scroll LEDs'),
    ("leds-unmasked", LED_BITS, "    return bios_shift;",
     "test_leds",
     "non-lock shift bits do not resend LEDs"),
    ("swap-caps-scroll", LED_BITS,
     "    return (u8)(((bios_shift >> 5) & 1) | (((bios_shift >> 4) & 1) << 1) |\n"
     "                (((bios_shift >> 6) & 1) << 2));", "test_leds",
     "Caps Lock alone sets LED bit 1"),
    ("ignore-led-clear", '    if (leds == *previous)',
     '    if (!leds || leds == *previous)',
     'test_leds', 'cleared lock state turns LEDs off'),
    ("callback-to-mailbox", 'if (mouse->owner == RDCU_MOUSE_WINDOWS) {\n        if (!rdcu_vmouse_current',
     'if (mouse->owner == RDCU_MOUSE_WINDOWS && report->buttons == 0) {\n        if (!rdcu_vmouse_current',
     'test_pointer', 'System VM callback is deferred without writing the DOS mailbox'),
    ("drop-callback-wheel", "        delta->wheel = mouse_sum(delta->wheel, report->wheel, -32768, 32767);",
     "        delta->wheel = 0;", "test_pointer",
     "lagging drag coalesces motion at the held button state"),
    ("lose-absolute-mode", "            entry->absolute = 1;",
     "            entry->absolute = 0;",
     "test_pointer",
     "System VM callback preserves normalized tablet endpoints"),
    ("schedule-every-report", 'if (!mouse->pending && !mouse->waiting_for_pm) {',
     'if (!mouse->waiting_for_pm) {',
     'test_pointer', 'two reports schedule only one System VM event'),
    ("shared-button-state", "    *report = entry->delta;\n"
     "    if (report->buttons != source->queue_buttons) {",
     "    *report = entry->delta;\n"
     "    report->buttons = source->entries[(source->head + source->count - 1) % "
     "RDCU_MOUSE_QUEUE_SIZE].delta.buttons;\n"
     "    if (report->buttons != source->queue_buttons) {",
     "test_pointer",
     "lagging drag delivers press, held motion and release in order"),
    ("drop-full-queue-release", "    if (!entry || entry->delta.buttons != buttons) {",
     "    if (entry && entry->delta.buttons == 2 && buttons == 0)\n        return;\n"
     "    if (!entry || entry->delta.buttons != buttons) {",
     "test_bounded_pointer",
     "full queue delivers every press and release in order across wrap"),
    ("overwrite-callback-motion", "            delta->x = mouse_sum(delta->x, report->x, -32768, 32767);",
     "            delta->x = mouse_sum(0, report->x, -32768, 32767);",
     "test_pointer",
     "lagging drag coalesces motion at the held button state"),
    ("skip-overflow-resync", "            source->head = source->count = 0;",
     "            return;", "test_bounded_pointer",
     "overflow resynchronizes directly to current net state"),
    ("no-resync-count", "        ++source->resynchronizations;",
     "        /* Counter omitted. */", "test_bounded_pointer",
     "one overflow counts once and logs one line without input data"),
    ("no-resync-log", '        log("System VM mouse state resynchronized");',
     "        (void)log;", "test_bounded_pointer",
     "one overflow counts once and logs one line without input data"),
    ("keep-queue-on-register", "    mouse->source.head = mouse->source.count = 0;",
     "    /* Keep pending entries. */", "test_bounded_pointer",
     "reregistration clears queue and delivered buttons"),
    ("keep-delivered-on-register", "    mouse->source.delivered = 0;",
     "    /* Keep delivered buttons. */", "test_bounded_pointer",
     "reregistration clears queue and delivered buttons"),
    ("motion-before-button", "    if (report->buttons != source->queue_buttons) {",
     "    if (0) {", "test_pointer",
     "lagging drag delivers press, held motion and release in order"),
    ("edge_at_previous_position", "        *report = entry->edge;",
     "        report->x = report->y = report->wheel = report->pan = report->absolute = 0;",
     "test_queued_absolute",
     "absolute tap without hover presses and releases at the new position"),
    ("take-after-callback",
     "                mouse_take(&mouse->source, &report);\n            }\n"
     "            exec->call(client, mouse->selector, mouse->offset, &report,\n"
     "                       mouse->source.delivered);",
     "            }\n"
     "            exec->call(client, mouse->selector, mouse->offset, &report,\n"
     "                       mouse->source.delivered);\n"
     "            if (mouse->source.count) mouse_take(&mouse->source, &report);",
     "test_callback_reports",
     "reports during delivery preserve later motion and the next transition"),
    ("drop-release-during-callback",
     "            previous = source->queue_buttons;",
     "            if (buttons == source->delivered)\n                return;\n"
     "            previous = source->queue_buttons;",
     "test_callback_reports",
     "overflow during delivery still releases the button"),
    ("commit-retired-callback", "if (delivered && rdcu_vmouse_current(mouse, generation))",
     "if (delivered)", "test_callback_reports",
     "completion cannot change the replacement registration's buttons"),
    ("overflow_at_17", "source->count == RDCU_MOUSE_TRANSITIONS &&",
     "source->count == RDCU_MOUSE_TRANSITIONS + 1 &&",
     "test_bounded_pointer",
     "overflow resynchronizes directly to current net state"),
    ("ignore_motion_slot",
     "source->count == RDCU_MOUSE_QUEUE_SIZE ||\n"
     "            (source->count == RDCU_MOUSE_TRANSITIONS &&\n"
     "             source->entries[source->head].delta.buttons != source->queue_buttons)",
     "source->count == RDCU_MOUSE_TRANSITIONS",
     "test_bounded_pointer",
     "motion coalesces in a full transition queue"),
    ("skip-occupied-slot-limit", "source->count == RDCU_MOUSE_QUEUE_SIZE ||",
     "0 ||", "test_bounded_pointer",
     "overflow at seventeen occupied slots resynchronizes without wrapping over the head"),
    ("overwrite-relative", "mouse_sum(block->dx, report->x, -32000, 32000)",
     "mouse_sum(0, report->x, -32000, 32000)", "test_pointer",
     "DOS owner gets accumulated relative motion and signed wheel"),
    ("reverse-wheel", "mouse_sum(block->wheel, report->wheel, -127, 127)",
     "mouse_sum(block->wheel, -report->wheel, -127, 127)",
     "test_pointer",
     "DOS owner gets accumulated relative motion and signed wheel"),
    ("overwrite-mailbox-presses", "    block->events |= (u8)(((presses & 7) << 4) | ((presses & 0x18) >> 2));",
     "    block->events = (block->events & (u8)~0x70) | (u8)(presses << 4);",
     "test_pointer",
     "DOS mailbox latches a press followed by release"),
    ("rescale-tablet", "        block->x = (u16)report->x;",
     "        block->x = (u16)(report->x >> 6);",
     "test_pointer",
     "tablet writes normalized position without adding relative motion"),
    ("swap-tablet-axis", "        block->y = (u16)report->y;",
     "        block->y = (u16)report->x;",
     "test_pointer",
     "latest tablet report replaces the full unsigned position"),
    ("accept-zero-size", 'size != mouse_size ||',
     '(size && size != mouse_size) ||',
     'test_mouse_offer', 'reject zero mouse size'),
    ("accept-short-size", 'size != mouse_size ||',
     'size > mouse_size ||',
     'test_mouse_offer', 'reject short mouse size'),
    ("accept-long-size", 'size != mouse_size ||',
     'size < mouse_size ||',
     'test_mouse_offer', 'reject long mouse size'),
    ("reject-segment-end", '(u32)offset + mouse_size > 0x10000UL',
     '(u32)offset + mouse_size >= 0x10000UL',
     'test_mouse_offer', 'accept last segment byte'),
    ("accept-segment-wrap", '(u32)offset + mouse_size > 0x10000UL',
     '(u32)offset + mouse_size > 0x10001UL',
     'test_mouse_offer', 'reject segment wrap'),
    ("reject-low-boundary", 'linear < low',
     'linear <= low',
     'test_mouse_offer', 'accept first conventional byte'),
    ("accept-below-low", 'linear < low',
     'linear < low - 1',
     'test_mouse_offer', 'reject below conventional memory'),
    ("reject-high-boundary", 'end > high',
     'end >= high',
     'test_mouse_offer', 'accept last conventional byte'),
    ("accept-above-high", 'end > high',
     'end > high + 1',
     'test_mouse_offer', 'reject end above conventional memory'),
    ("wrap-physical-address", '((u32)segment << 4) + offset',
     '(((u32)segment << 4) + offset) & 0xfffffUL',
     'test_mouse_offer', 'reject physical address above one megabyte'),
    ("accept-overlap-at-start", 'end > offer_linear',
     'end > offer_linear + 1',
     'test_mouse_offer', 'reject overlap at start of offer'),
    ("accept-overlap-at-end", 'linear < offer_linear + offer_size',
     'linear < offer_linear + offer_size - 1',
     'test_mouse_offer', 'reject overlap at end of offer'),
    ("reject-before-adjacency", 'end > offer_linear',
     'end >= offer_linear',
     'test_mouse_offer', 'accept adjacency before offer'),
    ("reject-after-adjacency", 'linear < offer_linear + offer_size',
     'linear <= offer_linear + offer_size',
     'test_mouse_offer', 'accept adjacency after offer'),
    ("ignore-segment-base", '((u32)segment << 4) + offset',
     '(u32)(segment >> 15) + offset',
     'test_mouse_offer', 'accept first conventional byte'),
    ("prepare-before-validation", '    if (size != mouse_size ||',
     '    set_mouse_offer_phase(offer, OFFER_PREPARED);\n    if (size != mouse_size ||',
     'test_mouse_offer', 'reject short mouse size'),
    ("use-legacy-offer-size", 'linear < offer_linear + offer_size',
     'linear < offer_linear + ((void)offer_size, 1792UL)',
     'test_mouse_offer', 'accept adjacency after offer'),
    ("bind-mailbox-at-prepared", "if (phase == OFFER_RUNNING)",
     "if (phase == OFFER_PREPARED || phase == OFFER_RUNNING)", "test_mailbox_lifetime",
     "Prepared validates without writing the mailbox"),
    ("wrong-absolute-bit", "        block->events |= 1;", "        block->events |= 2;",
     "test_absolute_route",
     "tablet writes both normalized words and sets exactly bit zero beside the press"),
    ("clear-position-on-relative", "    } else {\n        block->dx",
     "    } else {\n        block->events &= (u8)~1;\n        block->dx",
     "test_absolute_route",
     "relative release preserves unread absolute position and press"),
    ("clear-presses-on-tablet", "        block->events |= 1;",
     "        block->events = 1;",
     "test_absolute_route",
     "new tablet report preserves a different unread relative press"),
    ("publish-absolute-on-relative", '    } else {\n        block->dx',
     '    } else {\n        block->events |= 1;\n        block->dx',
     'test_absolute_route', 'relative movement resumes from the tablet position without replay'),
    ("drop-absolute-flag", '        block->events |= 1;',
     '        block->events &= (u8)~1;',
     'test_absolute_route', 'INT 33h scales both axes and applies absolute position after relative motion'),
    ("truncate-absolute-position", '        block->x = (u16)report->x;',
     '        block->x = (u16)(report->x >> 1);',
     'test_absolute_route', 'INT 33h scales both axes and applies absolute position after relative motion'),
    ("lose-absolute-zero", '        block->y = (u16)report->y;',
     '        block->y = (u16)(report->y ? report->y : 32768);',
     'test_absolute_route', 'reversed axis skips the tablet update and other axis reaches minimum'),
    ("drop-mailbox-wheel", '    block->wheel = (s8)mouse_sum(block->wheel, report->wheel, -127, 127);',
     '    block->wheel = 0;',
     'test_absolute_route', 'INT 33h keeps signed wheel across device changes'),
    ("write-stale-mailbox", "mailbox->generation != generation || !block", "!block",
     "test_mailbox_lifetime",
     "mailbox requires the current generation and a DOS owner"),
    ("write-after-revoke", "    mailbox->block = 0;\n    mailbox->generation = 0;",
     "    (void)mailbox;", "test_mailbox_lifetime",
     "revocation closes the mailbox before DOS resumes"),
    ("wrong-discovery-id", 'dw 6D40h                ; device id',
     'dw 3D34h                ; device id',
     'test_mouse_abi', 'INT 2Fh 1684h discovers only the RDC DDB PM entry'),
    ("swap-callback-pointer", "    rdcu_vmouse_register(mouse, cx, dx);",
     "    rdcu_vmouse_register(mouse, dx, cx);",
     "test_mouse_abi",
     "PM entry registers the CX selector and DX offset"),
    ("callback-wrong-di", "    regs->di = report->absolute ? 1 : 0;",
     "    regs->di = report->absolute ? 2 : 0;",
     "test_mouse_abi",
     "callback packs unsigned tablet words and DI one"),
    ("double-mailbox-wheel", 'mouse_sum(block->wheel, report->wheel, -127, 127)',
     'mouse_sum(block->wheel, 2 * report->wheel, -127, 127)',
     'test_absolute_route', 'INT 33h keeps signed wheel across device changes'),
    ("keep-windows-buttons-on-transfer", 'mouse->active || source->delivered;',
     '0;',
     'test_mouse_ownership', 'leaving Windows releases its held button without queued motion'),
    ("drop-release-on-pm-refusal", "    if (from_v86 && in_pm)",
     "    if (!in_pm) mouse->release_pending = 0;\n    if (from_v86 && in_pm)",
     "test_release_pm_retry",
     "qualified System VM event retries the release while DOS owns the pointer"),
    ("ignore-active-press-on-transfer", 'mouse->active || source->delivered;',
     'source->delivered;',
     'test_release_during_callback', 'deferred release reconciles the button from the active callback once'),
    ("retry-at-same-eligibility", 'if (!mouse->pending && !mouse->waiting_for_pm)',
     'if (!mouse->pending)',
     'test_release_pm_retry', 'repeated PM refusal waits for a new eligibility signal before each retry'),
    ("use-zero-event-at-wrap", '        if (++mouse->event_number == 0)\n            ++mouse->event_number;',
     '        ++mouse->event_number;',
     'test_release_event_rollover', 'wrapped event stops at the Windows to DOS ownership fence'),
    ("skip-unwind-rearm", 'if (rdcu_vmouse_current(mouse, mouse->generation) && mouse_delivery_owed(mouse))\n        post_callback(mouse, post);',
     'if (rdcu_vmouse_current(mouse, mouse->generation) && mouse_delivery_owed(mouse))\n        (void)post;',
     'test_release_during_callback', 'callback unwind posts a fresh event after the nested release dispatch'),
    ("unbounded-delivery", "delivered < RDCU_MOUSE_EVENT_DELIVERIES",
     "delivered < 3 * RDCU_MOUSE_EVENT_DELIVERIES",
     'test_delivery_budget', 'continuous callback input yields and posts a continuation'),
    ("skip-system-vm-retirement", 'void rdcu_mouse_teardown(RDCU_VMOUSE *mouse)\n{\n    rdcu_vmouse_register(mouse, 0, 0);',
     'void rdcu_mouse_teardown(RDCU_VMOUSE *mouse)\n{\n    (void)mouse;',
     'test_system_vm_teardown', 'System VM teardown retires pending work and rejects its old dispatch'),
    ("dispatch-stale-release", '        event.ownership != mouse->ownership ||\n',
     '',
     'test_release_fences', 'stale release event cannot dispatch into a newer ownership interval'),
    ("keep-release-on-retirement", "    mouse->release_pending = 0;\n    ++mouse->generation;",
     "    ++mouse->generation;", "test_release_fences",
     "retiring the registration cancels its pending ownership release"),
    ("admit-report-after-disable", '        if (!rdcu_vmouse_current(mouse, mouse->generation))\n            return;\n',
     '',
     'test_callback_disable', 'Disable prevents new reports from queuing or posting'),
    ("keep-dos-mailbox-on-transfer", '        rdcu_mouse_clear(mailbox->block);',
     '        (void)mailbox;',
     'test_mouse_ownership', 'leaving DOS releases its held button without a physical release'),
    ("use-owner-as-pm-caller", '    if (!system_vm)',
     '    if (mouse->owner != RDCU_MOUSE_WINDOWS || !system_vm)',
     'test_mouse_pm_caller', 'System VM can disable while DOS owns the pointer'),
    ("skip-mailbox-revoke-reset", "    rdcu_mouse_clear(mailbox->block);\n    mailbox->block = 0;",
     "    mailbox->block = 0;", "test_mailbox_lifetime",
     "revocation drops unread producer state and preserves DOS controls"),
    ("skip-mailbox-bind-reset", "    rdcu_mouse_clear(block);",
     "    /* Keep unread resident input. */", "test_mailbox_lifetime",
     "same-address bind starts with only the new producer input"),
    ("drop-pm-disable", "    if (ax == 2) {", "    if (ax == 3) {",
     "test_callback_disable",
     "System VM PM Disable retires the callback and clears its input state"),
    ("dispatch-current-generation", '    unsigned delivered = 0;\n\n    if (!mouse->pending',
     '    unsigned delivered = 0;\n\n    event.generation = mouse->post.generation;\n    if (!mouse->pending',
     'test_posted_generation', 'stale posted event leaves the replacement event pending'),
    ("clear-replacement-event", '        !rdcu_vmouse_current(mouse, event.generation))\n        return;',
     '        !rdcu_vmouse_current(mouse, event.generation)) {\n        mouse->pending = 0;\n        return;\n    }',
     'test_posted_generation', 'stale posted event leaves the replacement event pending'),
    ("lose-interrupt-post", '    *poll_pending = 1;',
     '    *poll_pending = 0;',
     'test_mouse_interrupt', 'mouse interrupt only posts work for either owner'),
    ("unclamped-edge", "entry->edge.x = mouse_sum(0, report->x, -32768, 32767);",
     "entry->edge.x = report->x;", "test_callback_limits",
     "callback edge saturates all four signed words"),
    ("unclamped-motion", "delta->y = mouse_sum(delta->y, report->y, -32768, 32767);",
     "delta->y += report->y;", "test_callback_limits",
     "coalesced callback motion saturates all four signed words"),
    ("mailbox-wheel-upper-limit", "mouse_sum(block->wheel, report->wheel, -127, 127)",
     "mouse_sum(block->wheel, report->wheel, -127, 126)", "test_mailbox_limits",
     "mailbox wheel saturates at positive 127"),
    ("mailbox-wheel-lower-limit", "mouse_sum(block->wheel, report->wheel, -127, 127)",
     "mouse_sum(block->wheel, report->wheel, -128, 127)", "test_mailbox_limits",
     "mailbox wheel saturates at negative 127"),
    ("stop-mailbox-sequence", "    ++block->sequence;",
     "    if (block->sequence != 255) ++block->sequence;", "test_mailbox_limits",
     "mailbox sequence wraps from FFh to 00h"),
    ("absolute-before-relative", "entry->absolute && !report->x && !report->y",
     "entry->absolute", "test_mixed_pointer",
     "one entry delivers relative motion before absolute position"),
    ("repeat-wheel-and-pan", "        entry->delta.x = entry->delta.y = entry->delta.wheel = entry->delta.pan = 0;\n"
     "        return;",
     "        entry->delta.x = entry->delta.y = 0;\n        return;",
     "test_mixed_pointer",
     "mixed callback entry delivers wheel and pan once"),
    ("swap-mailbox-axes", "mb_dx           dw 0\nmb_dy           dw 0",
     "mb_dy           dw 0\nmb_dx           dw 0",
     "test_mouse_offer",
     "layout 1 size and every field offset match the resident assembly"),
    ('drop-key-break', '            if (!(*down & mask))',
     '            if (keys->queued || !(*down & mask))', 'test_key_breaks', 'repeat flood keeps the key and modifier breaks in order'),
    ('keep-revoked-offer-phase', '    set_mouse_offer_phase(offer, OFFER_PENDING);',
     '    set_mouse_offer_phase(offer, OFFER_RUNNING);',
     'test_mailbox_lifetime', 'revocation retires the validated offer'),
    ("clear-hid-source-before-detach", "#if !(defined(RDCU_WIN386_INPUT) || defined(RDCU_TEST_ENH_INPUT))\n"
     "            SgHosts[i] = NULL;\n#endif", "            SgHosts[i] = NULL;",
     "test_hid_detach_source", "HID detach delivers the final A break"),
    ('collapse-key-sources', 'keys->down[source][usage >> 3]',
     'keys->down[0][usage >> 3]', 'test_shared_source',
     'A stays down while the second keyboard still holds it'),
    ('release-shared-code-early', 'if (--*held)', 'if (--*held && 0)',
     'test_shared_key', 'shared scan code stays down for the second HID usage'),
    ('treat-shared-code-as-repeat', '        if (breaking) {',
     '        if (!breaking && *held) *down |= (u8)mask;\n        if (breaking) {',
     'test_shared_key', 'second HID usage is independent even after the first make drains'),
    ('keep-refused-repeat', '&& keys->repeat) {', '&& keys->repeat && 0) {',
     'test_repeat_eviction', 'admission evicts the refused repeat and preserves reserved breaks in order'),
    ('skip-upper-clamp-after-lower', '    if (axis->position > axis->high)',
     '    else if (axis->position > axis->high)', 'test_int33_widths',
     'INT 33h applies both relative clamps on both axes with reversed limits'),
    ('disable-in-callback', '    if (ax == 2) {',
     '    if (ax == 2 && !mouse->active) {', 'test_retire_in_call', 'Disable during the Windows callback leaves it retired after unwind'),
    ('teardown-in-callback', 'void rdcu_mouse_teardown(RDCU_VMOUSE *mouse)\n{',
     'void rdcu_mouse_teardown(RDCU_VMOUSE *mouse)\n{\n    if (mouse->active) return;', 'test_retire_in_call', 'teardown during the Windows callback leaves it retired after unwind'),
    ('wide-cx', '    axis->position = (s16)((u16)axis->position + (u16)delta);',
     '    axis->position += delta;', 'test_int33_widths', 'INT 33h wraps CX before clamping a relative position'),
    ('wide-wheel', '    *wheel = (s8)((u8)*wheel + (u8)mailbox.wheel);',
     '    *wheel += mailbox.wheel;', 'test_int33_widths', 'INT 33h wraps unread wheel in a byte'),
    ('retain-mailbox-pointer', '    mailbox->block = 0;\n    mailbox->generation = 0;',
     '    mailbox->generation = 0;', 'test_mailbox_lifetime', 'revocation clears the mailbox pointer'),
    ('retain-mailbox-generation', '    mailbox->block = 0;\n    mailbox->generation = 0;',
     '    mailbox->block = 0;', 'test_mailbox_lifetime', 'revocation clears the mailbox generation'),
    ('missing-pm-entry', 'dd 0, Mouse_PM_API      ; V86/PM API procedures',
     'dd 0, 0                 ; V86/PM API procedures', 'test_mouse_abi', 'INT 2Fh 1684h discovers only the RDC DDB PM entry'),
)



LIVE_ALTERATIONS = (
    ("skip-offer-advance", "        input->ops->run_offer(input->offer);", "        (void)0;",
     "test_advance", "published Running moves the offer to Running and opens delivery"),
    ("advance-without-publication", "    if (input->offer && input->offer->phase == OFFER_PREPARED &&\n        input->ops->offer_running())",
     "    if (input->offer && input->offer->phase == OFFER_PREPARED)", "test_advance",
     "Prepared offer waits for the published Running phase"),
    ("advance-revoked-offer", "input->offer->phase == OFFER_PREPARED &&\n        input->ops->offer_running())",
     "input->offer->phase != OFFER_RUNNING &&\n        input->ops->offer_running())", "test_advance",
     "a revoked offer is not run again"),
    ("open-on-prepared", "input->offer->phase == OFFER_RUNNING;", "input->offer->phase != OFFER_PENDING;",
     "test_gate", "Prepared offer keeps delivery closed"),
    ("ignore-pm-admission", "input->offer_open && *input->offer_open &&", "input->offer_open &&",
     "test_gate", "closed PM admission closes delivery"),
    ("queue-while-closed", "    if (!rdcu_vinput_live(input))\n        return;\n    rdcu_vkbd_queue",
     "    rdcu_vkbd_queue", "test_gate", "closed delivery queues and schedules nothing"),
    ("force-in-pump", "    if (input->keys.queued)\n        request_event(input);",
     "    rdcu_vinput_event(input);", "test_key_route",
     "a key asks for the input event and waits for it"),
    ("drop-retained-key-retry", "    if (input->keys.queued || input->led_read_owed ||",
     "    if (input->led_read_owed ||", "test_key_route", "the tick asks again for a retained key"),
    ("lights-from-event", "            input->leds_owed = 1;",
     "            input->ops->set_leds(input->leds_wanted);", "test_leds",
     "the input event never calls into the HID class"),
    ("swap-num-caps-lights", "((leds & 1) ? ULED_NUM : 0) |\n           ((leds & 2) ? ULED_CAPS : 0);",
     "((leds & 2) ? ULED_NUM : 0) |\n           ((leds & 1) ? ULED_CAPS : 0);", "test_leds",
     "the next tick gives Caps Lock to the keyboards"),
    ("read-lights-every-tick", "if (input->led_ticks && !--input->led_countdown) {",
     "if (input->led_ticks) {", "test_leds", "lights are read on the measured period only"),
    ("wheel-without-flag", "report.wheel = (button_flags & UMOU_WHEEL) ? wheel : 0;",
     "report.wheel = wheel;", "test_pointer_route", "wheel counts only with the wheel flag"),
    ("lose-absolute", "report.absolute = absolute != 0;", "report.absolute = absolute && 0;",
     "test_pointer_route", "tablet position and buttons two and five reach the callback"),
    ("keep-released-button", "        if (button_flags & up[i])\n            input->buttons &= ~(1UL << i);\n",
     "        (void)up;\n", "test_pointer_route", "release clears the button after the delivered press"),
    ("dos-owner-as-windows",
     "return owner == input->ops->sys_vm() ? RDCU_MOUSE_WINDOWS : RDCU_MOUSE_DOS;",
     "return RDCU_MOUSE_WINDOWS;", "test_dos_owner",
     "DOS-owned reports accumulate in the mailbox without a callback"),
    ("no-owner-as-dos", "    if (!owner)\n        return RDCU_MOUSE_NO_OWNER;\n", "",
     "test_dos_owner", "no owner leaves the mailbox cleared and posts nothing"),
    ("post-to-mouse-owner", "input->ops->priority_event(input->ops->sys_vm(), post.id);",
     "input->ops->priority_event(input->ops->mouse_owner(), post.id);", "test_owner_change",
     "leaving Windows posts the release"),
    ("dispatch-reused-slot", "if (!reference || event.id != reference)", "if (!reference)",
     "test_slot_reuse", "an event whose slot was reused is rejected by its ID"),
    ("keep-stale-slot-event",
     "    if (input->post_handles[slot])\n        input->ops->cancel_priority(input->post_handles[slot]);\n"
     "    input->post_handles[slot] = 0;\n    input->posts[slot] = post;",
     "    input->posts[slot] = post;", "test_slot_reuse",
     "a reused slot cancels its older unentered event"),
    ("cancel-entered-event", "    input->post_handles[slot] = 0;\n    rdcu_mouse_dispatch(",
     "    rdcu_mouse_dispatch(", "test_close", "close cancels only the unentered priority event"),
    ("keep-keys-on-close", "    clear_keys(&input->keys);\n    input->buttons = 0;\n    input->leds_owed",
     "    input->buttons = 0;\n    input->leds_owed", "test_close",
     "close drops queued keys and closes delivery"),
    ("keep-input-event-on-close",
     "        input->ops->cancel_global(input->event_handle);", "        (void)0;",
     "test_close", "close cancels the pending input event"),
    ("unscheduled-stays-pending",
     "        input->mouse->pending = 0;\n        input->mouse->waiting_for_pm = 1;\n", "",
     "test_post_retry", "an unscheduled event waits for an eligibility signal"),
    ("no-eligibility-in-event", "    rdcu_mouse_pm_eligible(input->mouse, post_mouse);\n", "",
     "test_post_retry", "the input event reposts the waiting delivery"),
    ("client-high-words-lost", "    return (dword & 0xFFFF0000UL) | value;", "    return (dword & 0) | value;",
     "test_client_regs", "callback registers fill the client low words and keep the high words"),
    ("client-bx-from-cx", "low_word(client[CLIENT_EBX], regs.bx);", "low_word(client[CLIENT_EBX], regs.cx);",
     "test_client_regs", "callback registers fill the client low words and keep the high words"),
    ("wrong-high-linear", "CB_HIGH_LINEAR = 1 };", "CB_HIGH_LINEAR = 2 };", "test_client_regs",
     "control block status and memory come from dwords zero and one"),
    ("collapse-plat-key-source", "rdcu_vinput_key(bound, source, usage, sc, (unsigned)n);",
     "rdcu_vinput_key(bound, source & 0, usage, sc, (unsigned)n);", "test_key_sources",
     "a key held on a second keyboard keeps its make until both release"),
    ("speed-not-applied", "        mouse_speed(&report.x, &report.y);", "        (void)0;",
     "test_pointer_speed", "200 percent doubles the motion"),
    ("speed-scales-a-position", "    if (!report.absolute) {\n", "    {\n",
     "test_pointer_speed", "a tablet position is not scaled"),
    ("speed-overflows", "        report.x = reach(report.x);\n", "",
     "test_pointer_speed", "a huge motion keeps its direction"),
    ("speed-clips-too-soon", "return v > 5000000 ? 5000000 : v < -5000000 ? -5000000 : v;",
     "return v > 32767 ? 32767 : v < -32767 ? -32767 : v;",
     "test_pointer_speed", "the largest 16-bit motion is halved whole"),
    ("speed-remainder-lost", "    rx = x - (s32)*dx * 100;", "    rx = 0;",
     "test_pointer_speed", "50 percent keeps the remainder of slow motion"),
)

# Register use of each wrapper (VDAG31.TXT), comments and spacing removed.
INPUT_ABI = {
    "_rdcu_mouse_event_thunk": ("pushfd", "pushad", "cld", "push edx", "push ebp", "push ebx",
                                "call _rdcu_mouse_event_c", "add esp, 12", "popad", "popfd", "ret"),
    "_rdcu_vmm_sys_vm": ("pushad", "service 00010003h", "mov [esp+28], ebx", "popad", "ret"),
    "_rdcu_vkd_force": ("pushad", "mov esi, [esp+36]", "mov ecx, [esp+40]", "service 000D0007h",
                        "jc .left", "xor ecx, ecx", ".left: mov [esp+28], ecx", "popad", "ret"),
    "_rdcu_vkd_owner": ("pushad", "service 000D0008h", "mov [esp+28], ebx", "popad", "ret"),
    "_rdcu_vmd_owner": ("pushad", "service 000C0002h", "mov [esp+28], ebx", "popad", "ret"),
    "_rdcu_vmm_priority_event": ("pushad", "mov eax, High_Pri_Device_Boost", "mov ebx, [esp+36]",
                                 "mov ecx, PEF_Wait_For_STI | PEF_Always_Sched", "mov esi, [esp+40]",
                                 "mov edx, [esp+44]", "xor edi, edi", "service 00010014h",
                                 "mov [esp+28], esi", "popad", "ret"),
    "_rdcu_vmm_cancel_priority": ("pushad", "mov esi, [esp+36]", "service 00010015h", "popad", "ret"),
    "_rdcu_vmm_save_client": ("pushad", "mov ebx, [esp+36]", "mov edi, [esp+44]", "mov ebp, [esp+40]",
                              "service 0001008Dh", "popad", "ret"),
    "_rdcu_vmm_restore_client": ("pushad", "mov ebx, [esp+36]", "mov esi, [esp+44]", "mov ebp, [esp+40]",
                                 "service 0001008Eh", "popad", "ret"),
    "_rdcu_vmm_far_call": ("pushad", "mov ebx, [esp+36]", "mov ecx, [esp+44]", "mov edx, [esp+48]",
                           "mov ebp, [esp+40]", "service 00010048h", "popad", "ret"),
}
CALLBACK_MACRO = ("%macro callback 2", "extern %2", "global %1", "%1:", "pushfd", "pushad", "cld",
                  "push ebp", "push ebx", "call %2", "add esp, 8", "popad", "popfd", "ret", "%endmacro")
INPUT_CALLBACKS = ("callback _rdcu_input_event_thunk, _rdcu_input_event_c",)
# The bindings hand each VMM service its own thunk (src/win386/rdcuvinb.c).
BINDING_ROUTES = ("vmm_global_event((void *)rdcu_input_event_thunk, 0)",
                  "rdcu_vmm_priority_event(vm, (void *)rdcu_mouse_event_thunk, reference)")
DRV_GATE = ("mov ax, 1600h", "int 2Fh", "test al, 7Fh", "jnz .enhanced", "call mbox_setup")
INPUT_EQU = {"High_Pri_Device_Boost": "00001000h", "PEF_Wait_For_STI": "1", "PEF_Always_Sched": "8"}
CLIENT_SERVICES = {"_rdcu_vmm_begin_nest": "00010083h", "_rdcu_vmm_end_nest": "00010086h",
                   "_rdcu_vmm_resume": "00010085h", "_rdcu_vmm_set_pm": "0001008Ah",
                   "_rdcu_vmm_set_v86": "00010089h"}
CLIENT_MACRO = ("%macro client_service 2", "global %1", "%1:", "pushad", "mov ebx, [esp+36]",
                "mov ebp, [esp+40]", "service %2", "popad", "ret", "%endmacro")
DRV_ENABLE = ("mov ax, 1684h", "mov bx, RDC_VXD_ID", "xor di, di", "mov es, di", "int 2Fh",
              "mov ax, es", "or ax, di", "jz .ps2", "mov [vxd_entry], di", "mov [vxd_entry+2], es",
              "mov ax, 1", "mov cx, cs", "mov dx, MouseCallback", "call far [vxd_entry]",
              "test ax, ax", "jz .ps2", "mov word [vxd_entry], 0", "mov word [vxd_entry+2], 0",
              ".ps2: call bios_ps2_enable", ".nombox:", "mov byte [enabled], 1")
DRV_DISABLE = ("cmp word [vxd_entry+2], 0", "je .novxd", "mov ax, 2", "call far [vxd_entry]",
               "mov word [vxd_entry], 0", "mov word [vxd_entry+2], 0")
DRV_CALLBACK = ("MouseCallback:", "push ds", "push es", "push bp", "push di", "push si", "push dx",
                "push cx", "push bx", "push ax", "push ax", "mov ax, DGROUP", "mov ds, ax", "pop ax",
                "pushf", "cli", "mov [usb_btn], cl", "or cl, [ps2_btn]", "test di, 1", "jz .rel",
                "mov byte [absmode], 1", ".rel: call post", "popf_if", "pop ax",
                "pop bx", "pop cx", "pop dx", "pop si", "pop di", "pop bp", "pop es", "pop ds",
                "%ifdef RDCU_TEST_TRANSFER", "mov ax, 5244h", "%endif", "retf")

ABI_ALTERATIONS = (
    ("force-count-in-esi", VMM_ASM, "        mov esi, [esp+36]\n        mov ecx, [esp+40]\n        service 000D0007h",
     "        mov ecx, [esp+36]\n        mov esi, [esp+40]\n        service 000D0007h", "_rdcu_vkd_force"),
    ("force-ignores-carry", VMM_ASM, "        jc .left\n        xor ecx, ecx\n", "", "_rdcu_vkd_force"),
    ("priority-may-call-now", VMM_ASM, "mov ecx, PEF_Wait_For_STI | PEF_Always_Sched",
     "mov ecx, PEF_Wait_For_STI", "_rdcu_vmm_priority_event"),
    ("priority-flag-value", VMM_ASM, "PEF_Always_Sched      equ 8", "PEF_Always_Sched      equ 4",
     "PEF_Always_Sched"),
    ("thunk-reference-last", VMM_ASM, "        push edx\n        push ebp\n        push ebx\n        call _rdcu_mouse_event_c",
     "        push ebp\n        push edx\n        push ebx\n        call _rdcu_mouse_event_c", "_rdcu_mouse_event_thunk"),
    ("nest-without-client", VMM_ASM, "        mov ebp, [esp+40]\n        service %2", "        service %2",
     "client_service"),
    ("resume-wrong-service", VMM_ASM, "client_service _rdcu_vmm_resume, 00010085h",
     "client_service _rdcu_vmm_resume, 00010084h", "_rdcu_vmm_resume"),
    ("far-call-offset-in-ecx", VMM_ASM, "        mov ecx, [esp+44]\n        mov edx, [esp+48]",
     "        mov ecx, [esp+48]\n        mov edx, [esp+44]", "_rdcu_vmm_far_call"),
    ("drv-winusb-id", MOUSE_DRV, "RDC_VXD_ID      equ 6D40h", "RDC_VXD_ID      equ 3D34h", "RDC_VXD_ID"),
    ("drv-swap-callback-words", MOUSE_DRV, "        mov cx, cs\n        mov dx, MouseCallback",
     "        mov dx, cs\n        mov cx, MouseCallback", "Enable"),
    ("drv-keep-refused-entry", MOUSE_DRV, "        test ax, ax\n        jz .ps2\n        mov word [vxd_entry], 0",
     "        jmp .ps2\n        mov word [vxd_entry], 0", "Enable"),
    ("drv-without-ps2", MOUSE_DRV, ".ps2:   call bios_ps2_enable\n", ".ps2:\n", "Enable"),
    ("drv-no-disable", MOUSE_DRV, "        mov ax, 2                       ; RDCUENH.386: disable the callback\n        call far [vxd_entry]\n",
     "", "Disable"),
    ("input-thunk-to-mouse-handler", VMM_ASM, "callback _rdcu_input_event_thunk, _rdcu_input_event_c",
     "callback _rdcu_input_event_thunk, _rdcu_mouse_event_c", "_rdcu_input_event_thunk"),
    ("input-thunk-without-frame", VMM_ASM, "        push ebp\n        push ebx\n        call %2",
     "        push ebx\n        push ebp\n        call %2", "callback"),
    ("global-event-mouse-thunk", BINDING, "vmm_global_event((void *)rdcu_input_event_thunk, 0)",
     "vmm_global_event((void *)rdcu_mouse_event_thunk, 0)", "vmm_global_event"),
    ("priority-event-input-thunk", BINDING, "(void *)rdcu_mouse_event_thunk, reference)",
     "(void *)rdcu_input_event_thunk, reference)", "rdcu_vmm_priority_event"),
    ("drv-without-the-endpoint", MOUSE_DRV, "        jnz .enhanced\n", "        jnz .nombox\n",
     "enhanced mode gate"),
    ("drv-drop-absolute", MOUSE_DRV, "        mov byte [absmode], 1\n.rel:   call post",
     "        nop\n.rel:   call post", "MouseCallback"),
)


def asm_lines(text):
    """Code lines without comments, spacing made one."""
    out = []
    for line in text.replace("\r\n", "\n").split("\n"):
        code = re.sub(r"[ \t]+", " ", line.split(";", 1)[0]).strip()
        if code:
            out.append(code)
    return out


def has_run(lines, run):
    run = list(run)
    return any(lines[i:i + len(run)] == run for i in range(len(lines) - len(run) + 1))


def abi_errors(vmm_text, drv_text, ddb_text, binding_text):
    """The wrapper and endpoint register rules that do not hold."""
    errors = []
    lines = asm_lines(vmm_text)
    if not has_run(lines, CALLBACK_MACRO):
        errors.append("callback")
    for line in INPUT_CALLBACKS:
        if lines.count(line) != 1:
            errors.append("_rdcu_input_event_thunk")
    binding = re.sub(r"\s+", " ", binding_text)
    for route in BINDING_ROUTES:
        if binding.count(route) != 1:
            errors.append(route.split("(", 1)[0])
    for label, body in INPUT_ABI.items():
        if not has_run(lines, ("global " + label, label + ":", *body)):
            errors.append(label)
    for name, value in INPUT_EQU.items():
        if f"{name} equ {value}" not in lines:
            errors.append(name)
    if not has_run(lines, CLIENT_MACRO):
        errors.append("client_service")
    for label, operand in CLIENT_SERVICES.items():
        if f"client_service {label}, {operand}" not in lines:
            errors.append(label)
    drv = asm_lines(drv_text)
    device = re.search(r"^ +dw ([0-9A-F]+)h +; device id$", ddb_text, re.MULTILINE)
    if not device or f"RDC_VXD_ID equ {device[1]}h" not in drv:
        errors.append("RDC_VXD_ID")
    if not has_run(drv, (".enhanced:", *DRV_ENABLE)):
        errors.append("Enable")
    if not has_run(drv, DRV_GATE) or drv.count("jnz .enhanced") != 1:
        errors.append("enhanced mode gate")
    if not has_run(drv, DRV_DISABLE):
        errors.append("Disable")
    if not has_run(drv, DRV_CALLBACK):
        errors.append("MouseCallback")
    return errors


def check_abi():
    texts = {path: path.read_text(encoding="ascii") for path in (VMM_ASM, MOUSE_DRV, DDB, BINDING)}
    errors = abi_errors(texts[VMM_ASM], texts[MOUSE_DRV], texts[DDB], texts[BINDING])
    if errors:
        raise SystemExit(f"input service register rules do not hold: {errors}")
    for name, path, old, new, expected in ABI_ALTERATIONS:
        if texts[path].replace("\r\n", "\n").count(old) != 1:
            raise SystemExit(f"{name}: expected one source match")
        altered = dict(texts)
        altered[path] = texts[path].replace("\r\n", "\n").replace(old, new)
        errors = abi_errors(altered[VMM_ASM], altered[MOUSE_DRV], altered[DDB], altered[BINDING])
        if expected not in errors:
            raise SystemExit(f"{name}: not rejected for {expected}: {errors}")
        print(f"{name} rejected: {expected}", flush=True)
    print(f"enhinalt: input register rules hold, {len(ABI_ALTERATIONS)} altered copies rejected")

def write_mouse_layout(source, ddb, work):
    text = source.read_text(encoding="ascii")
    block = text.split("\nmq_flags ", 1)[1].split("\nmouse_block_end:", 1)[0]
    offset = 0
    definitions = []
    for line in ("mq_flags " + block).splitlines():
        declaration = re.fullmatch(r"(\w+)\s+d([bw])\s+0\s*", line.split(";", 1)[0])
        if not declaration:
            raise SystemExit(f"Unexpected resident mouse declaration: {line}")
        label, width = declaration.groups()
        definitions.append(f"#define ASM_{label} {offset}")
        offset += {"b": 1, "w": 2}[width]
    definitions.append(f"#define ASM_MOUSE_SIZE {offset}")
    definitions.append('#include "rdcuhost.h"')
    offer_header = (ROOT / "src/include/rdcuho.h").read_text(encoding="ascii")
    for name in ("RDHO_SIZE", "RDHO_SETTING_MAX", "RDHO_LOW", "RDHO_HIGH"):
        definition = re.search(rf"^#define {name} .+$", offer_header, re.MULTILINE)
        if not definition:
            raise SystemExit(f"Missing offer constant {name}")
        definitions.append(definition[0])
    entry = ddb.read_text(encoding="ascii")
    device = re.search(r"^ +dw ([0-9A-F]+)h +; device id$", entry, re.MULTILINE)
    if not device:
        raise SystemExit("Missing DDB device ID")
    definitions.append(f"#define DDB_DEVICE 0x{device[1]}")
    definitions.append(f"#define DDB_PM {int('dd 0, Mouse_PM_API' in entry)}")
    (work / "mouse-layout.h").write_text("\n".join(definitions) + "\n",
                                        encoding="ascii", newline="\r\n")


def run_case(exe, work, scenario, case, failed, model="enhkbmodel"):
    result = subprocess.run([exe, scenario, case], cwd=work, capture_output=True,
                            text=True, timeout=10)
    stderr = f"FAIL {case}\n" if failed else ""
    stdout = f"{model}: 1 checks, {int(failed)} failures\n"
    if (result.returncode, result.stdout, result.stderr) != (int(failed), stdout, stderr):
        raise SystemExit(f"{work.name}: {scenario}: expected exit {int(failed)} for {case}, got "
                         f"exit {result.returncode}\n{result.stdout}{result.stderr}")


def build_model(cc, work, includes, model, keyboard, mouse_exec, layout, ddb, hid_adapter):
    exe = work / "enhkbmodel"
    env = dict(os.environ, TMPDIR=str(work))
    write_mouse_layout(layout, ddb, work)
    subprocess.run([
        cc, "-m32", "-std=c89", "-pedantic", "-Wall", "-Wextra", "-Werror",
        "-Wno-unknown-pragmas", "-Wno-long-long", "-Wno-missing-field-initializers",
        "-DRDCU_TEST_ENH_INPUT",
        "-I", work, "-I", ROOT / "src/common", "-I", ROOT / "src/dos",
        "-I", ROOT / "src/win386", "-I", ROOT / "src/adapt",
        *(f"-I{path}" for path in includes),
        "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
        model, keyboard, mouse_exec, hid_adapter, ROOT / "src/common/rdcukey.c", "-o", exe,
    ], cwd=work, env=env, check=True, timeout=60)
    return exe


def build_live(cc, work, includes, model, host, keyboard, mouse_exec, keys, speed):
    exe = work / "enhinlive"
    env = dict(os.environ, TMPDIR=str(work))
    subprocess.run([
        cc, "-m32", "-std=c89", "-pedantic", "-Wall", "-Wextra", "-Werror",
        "-Wno-unknown-pragmas", "-Wno-long-long", "-Wno-missing-field-initializers",
        "-DRDCU_TEST_ENH_INPUT",
        "-I", ROOT / "src/common", "-I", ROOT / "src/dos",
        "-I", ROOT / "src/win386", "-I", ROOT / "src/adapt",
        *(f"-I{path}" for path in includes),
        model, host, keyboard, mouse_exec, keys, speed, "-o", exe,
    ], cwd=work, env=env, check=True, timeout=60)
    return exe


def check_live(cc, work, includes):
    paths = (LIVE_MODEL, LIVE_HOST, KEYBOARD, MOUSE_EXEC, KEYS, SPEED)
    live = work / "live"
    live.mkdir(exist_ok=True)
    baseline = build_live(cc, live, includes, *paths)
    subprocess.run([baseline], cwd=live, check=True, timeout=10)
    originals = {path: path.read_text(encoding="ascii") for path in paths}
    for name, old, new, scenario, expected in LIVE_ALTERATIONS:
        matches = [path for path, content in originals.items() if old in content]
        if len(matches) != 1 or originals[matches[0]].count(old) != 1:
            raise SystemExit(f"{name}: expected one source match")
        folder = live / name
        folder.mkdir(exist_ok=True)
        path = matches[0]
        source = folder / path.name
        source.write_text(originals[path].replace(old, new), encoding="ascii", newline="\r\n")
        run_case(baseline, live, scenario, expected, failed=False, model="enhinlive")
        altered = build_live(cc, folder, includes,
                             *(source if item == path else item for item in paths))
        run_case(altered, folder, scenario, expected, failed=True, model="enhinlive")
        print(f"{name} rejected: {expected}", flush=True)
    print(f"enhinalt: {len(LIVE_ALTERATIONS)} live input altered copies rejected")


NAMED_LINES = (
    ("HidReportWheel", "    X(1, HIDREPORTWHEEL, \"RdcUsbHidReportWheel\") \\\n"),
    ("HidMouseInterval", "    X(2, HIDMOUSEINTERVAL, \"RdcUsbHidMouseInterval\") \\\n"),
    ("HidTouchHoldTime", "    X(3, HIDTOUCHHOLDTIME, \"RdcUsbHidTouchHoldTime\") \\\n"),
    ("StorageMaxDisks", "    X(4, STORAGEMAXDISKS, \"RdcUsbStorageMaxDisks\") \\\n"),
    ("StorageMaxTransferKB", " \\\n    X(5, STORAGEMAXTRANSFERKB, \"RdcUsbStorageMaxTransferKB\")"),
)


def check_named(cc, work, includes, classes, source):
    """The list of rdcuho.h with each setting dropped in turn."""
    header = (ROOT / "src/include/rdcuho.h").read_text(encoding="ascii")
    for name, line in NAMED_LINES:
        if header.count(line) != 1:
            raise SystemExit(f"{name}: expected one source match")
        folder = work / ("drop-" + name)
        folder.mkdir(exist_ok=True)
        (folder / "rdcuho.h").write_text(header.replace(line, ""), encoding="ascii")
        copy = folder / CLASS_BINDING.name
        copy.write_text(source, encoding="ascii")
        exe = build_class(cc, folder, includes, classes, copy, folder)
        if subprocess.run([exe], stdout=subprocess.DEVNULL, timeout=10).returncode != 1:
            raise SystemExit(f"{name} dropped: not rejected")
        print(f"{name} dropped: rejected", flush=True)


CLASS_ALTERATIONS = (
    ("hid-bound-despite-nohid", "(!(rdcu_offered.settings.opts & RDHO_OPT_NOHID) &&", "(1 &&"),
    ("storage-bound-despite-nomsc", "(!(rdcu_offered.settings.opts & RDHO_OPT_NOMSC) &&", "(1 &&"),
    ("switches-swapped", "settings.opts & RDHO_OPT_NOHID)", "settings.opts & RDHO_OPT_NOMSC)"),
    ("speed-not-handed-on", "rdcu_mspeed = (u8)(rdcu_offered.settings.pointer_speed / 2);",
     "rdcu_mspeed = 0;"),
    ("speed-not-halved", "(u8)(rdcu_offered.settings.pointer_speed / 2)",
     "(u8)rdcu_offered.settings.pointer_speed"),
)


def build_class(cc, work, includes, classes, source, header=None):
    """The image's own binding file, taken from the folder of source."""
    exe = work / "clsmod"
    subprocess.run([
        cc, "-m32", "-std=gnu99", "-Wall", "-Wno-unknown-pragmas", "-Wno-unused-function",
        "-DRDCU_ON_CONTRACT", "-DRDCU_WIN386_INPUT", "-DRDCU_POLL_CLASSES", "-D__cdecl=",
        *(("-iquote", header, "-I", header) if header else ()),
        "-I", source.parent, "-I", ROOT / "src/common", "-I", ROOT / "src/dos",
        "-I", ROOT / "src/win386", "-I", ROOT / "src/adapt", "-I", ROOT / "src/vxd",
        "-I", ROOT / "src/include", "-I", includes[0].parents[1] / "hostlib/vxd",
        *(f"-I{path}" for path in (*includes, *classes)),
        "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
        CLASS_MODEL, "-o", exe,
    ], cwd=work, env=dict(os.environ, TMPDIR=str(work)), check=True, timeout=60)
    return exe


def check_class(cc, work, includes, classes):
    folder = work / "class"
    folder.mkdir(exist_ok=True)
    original = CLASS_BINDING.read_text(encoding="ascii")
    source = folder / CLASS_BINDING.name
    source.write_text(original, encoding="ascii")
    subprocess.run([build_class(cc, folder, includes, classes, source)], check=True, timeout=10)
    for name, old, new in CLASS_ALTERATIONS:
        if original.count(old) != 1:
            raise SystemExit(f"{name}: expected one source match")
        altered = folder / name
        altered.mkdir(exist_ok=True)
        source = altered / CLASS_BINDING.name
        source.write_text(original.replace(old, new), encoding="ascii")
        exe = build_class(cc, altered, includes, classes, source)
        if subprocess.run([exe], stdout=subprocess.DEVNULL, timeout=10).returncode != 1:
            raise SystemExit(f"{name}: not rejected")
        print(f"{name} rejected", flush=True)
    check_named(cc, folder, includes, classes, original)
    print(f"enhinalt: {len(CLASS_ALTERATIONS)} class binding altered copies rejected")


ROUTE_ALTERATIONS = (
    ("no-bind", "if (RdcuXhciPswBind(ctl, psw_hook, psw) != RDCU_OK)", "if (0)"),
    ("noroute-ignored", "if (rdcu_offered.settings.opts & RDHO_OPT_NOROUTE)", "if (0)"),
    ("no-restore", "status = RdcuPswRestore(&psw->io, &psw->state, 0);", "status = RDCU_OK;"),
    ("restore-without-the-proof", "psw->io.HaltedOrFenced = RDCU_TRUE;", ";"),
    ("any-controller", "if (!RdcuPswEligible(&id))", "if (0)"),
    ("gone-still-written", "    if (psw->retired)\n        return RDCU_E_GONE;\n", ""),
    ("nothing-owed", "return !psw->retired && psw->state.Pending != 0;", "return 0;"),
    ("no-reapply", "status = RdcuPswReapply(&psw->io, &psw->state, 0);", "status = RDCU_OK;"),
)


def build_route(cc, work, includes, core, source):
    exe = work / "pswmod"
    subprocess.run([
        cc, "-m32", "-std=gnu99", "-Wall", "-Wno-unknown-pragmas", "-Wno-unused-function",
        "-DRDCU_ON_CONTRACT", "-D__cdecl=",
        "-I", source.parent, "-I", ROOT / "src/vxd", "-I", ROOT / "src/include",
        "-I", ROOT / "src/common", "-I", core / "hostlib/vxd", "-I", core / "src/common",
        *(f"-I{path}" for path in includes),
        ROUTE_MODEL, core / "src/common/rdcupsw.c", "-o", exe,
    ], cwd=work, env=dict(os.environ, TMPDIR=str(work)), check=True, timeout=60)
    return exe


def check_route(cc, work, includes):
    folder = work / "route"
    folder.mkdir(exist_ok=True)
    core = includes[0].parents[1]
    original = ROUTING.read_text(encoding="ascii")
    source = folder / ROUTING.name
    source.write_text(original, encoding="ascii")
    subprocess.run([build_route(cc, folder, includes, core, source)], check=True, timeout=10)
    for name, old, new in ROUTE_ALTERATIONS:
        if original.count(old) != 1:
            raise SystemExit(f"{name}: expected one source match")
        altered = folder / name
        altered.mkdir(exist_ok=True)
        source = altered / ROUTING.name
        source.write_text(original.replace(old, new), encoding="ascii")
        exe = build_route(cc, altered, includes, core, source)
        if subprocess.run([exe], stdout=subprocess.DEVNULL, timeout=10).returncode != 1:
            raise SystemExit(f"{name}: not rejected")
        print(f"{name} rejected", flush=True)
    print(f"enhinalt: {len(ROUTE_ALTERATIONS)} port routing altered copies rejected")


def dependency(name, variable, header):
    vendored = ROOT / "tools" / name
    default = vendored if (vendored / header).is_file() else ROOT.parent / name
    checkout = Path(os.environ.get(variable, default)).resolve()
    if not (checkout / header).is_file():
        raise SystemExit(f"{variable} must name a {name} checkout with {header}")
    return checkout / "src"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default="gcc")
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    core = dependency("rdc-usb-core", "RDCU_CORE", "src/include/rdcuhost.h")
    classes = dependency("rdc-usb-function-drivers", "RDCU_CLASS", "src/basic/hid/rdcuhdin.h")
    includes = (core / "include", classes / "include", classes / "basic/hid")
    paths = (MODEL, KEYBOARD, MOUSE_EXEC, MOUSE_LAYOUT, DDB, HID_ADAPTER)
    baseline = build_model(args.cc, work, includes, *paths)
    subprocess.run([baseline], cwd=work, check=True, timeout=10)
    originals = {path: path.read_text(encoding="ascii") for path in paths}
    for name, old, new, scenario, expected in ALTERATIONS:
        matches = [path for path, content in originals.items() if old in content]
        if len(matches) != 1 or originals[matches[0]].count(old) != 1:
            raise SystemExit(f"{name}: expected one source match")
        folder = work / name
        folder.mkdir(exist_ok=True)
        path = matches[0]
        source = folder / path.name
        source.write_text(originals[path].replace(old, new), encoding="ascii", newline="\r\n")
        run_case(baseline, work, scenario, expected, failed=False)
        altered = build_model(args.cc, folder, includes,
                              *(source if item == path else item for item in paths))
        run_case(altered, folder, scenario, expected, failed=True)
        print(f"{name} rejected: {expected}", flush=True)
    print(f"enhinalt: {len(ALTERATIONS)} altered copies rejected")
    check_live(args.cc, work, includes)
    check_route(args.cc, work, includes)
    check_class(args.cc, work, includes, (classes / "common", classes / "basic/storage"))
    check_abi()


if __name__ == "__main__":
    main()
