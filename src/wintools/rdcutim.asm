; SYSTEM's far entry in the timing probe (record 0016, section 14.13).
bits 16
segment _TEXT public class=CODE use16
extern system_tick_
global rdcu_tim_entry

rdcu_tim_entry:
        pushf
        pushad
        cld
        call far system_tick_
        popad
        popf
        retf
