/* rdcukey.h - the body's key translation (rdcukey.c): what it gives its host
   and what it asks of it.

   Written new in rdc-usb-dos (design record 0003, section 2); not from WINUSB,
   whose core.h declares plat_key among its own seam (not carried, D28). */
#ifndef RDCUKEY_H
#define RDCUKEY_H

#include "rdcucpu.h"

/* The host: set-1 scan code bytes, as a PS/2 keyboard would send them, to the
   system (on DOS, the keyboard controller's queue: rdcukq.c). */
#if defined(RDCU_WIN386_INPUT) || defined(RDCU_TEST_ENH_INPUT)
#ifdef RDCU_WIN386_BT
/* 16 for the HID instances, 4 for the bridge's keyboards (design record 0054). */
#define RDCU_KEY_SOURCES 20
#else
#define RDCU_KEY_SOURCES 16
#endif
void plat_key(unsigned source, u8 usage, const u8 *sc, int n);
#else
void plat_key(const u8 *sc, int n);
#endif

/* rdcukey.c: one key event of rdc-usb-function-drivers' HID core, a usage of the
   Keyboard/Keypad page (HID Usage Tables, the chapter of page 07h; modifiers
   E0h to E7h), brk nonzero at its release; a typematic repeat is a further
   press. */
#if defined(RDCU_WIN386_INPUT) || defined(RDCU_TEST_ENH_INPUT)
void rdcu_key_event(unsigned source, u32 usage, int brk);
#else
void rdcu_key_event(u32 usage, int brk);
#endif

/* rdcukey.c: BX of INT 16h AX=0305h (set the typematic rate and delay) as the
   HID core's HidSetTypematic takes it, a delay in ms and whole repeats a
   second; 0 for a BX out of range (design record 0003, section 3.2). */
int rdcu_typematic(u32 bx, u32 *delay_ms, u32 *rate);

#endif
