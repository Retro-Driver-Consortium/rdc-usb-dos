/* rdcuvasy.c - the software synthesizer (rdc-usb-function-drivers' rdcuausy.c)
   as the enhanced mode sound part compiles it: its voices, channels and buffer
   in the part's block of pages, as rdcuvaen.c has the engine's.

   Written new in rdc-usb-dos; not from WINUSB. */
#include "rdcuauen.h"
#define vo      (*rdcu_p_vo)
#define chs     (*rdcu_p_chs)
#define ibuf    (*rdcu_p_ibuf)
#include "rdcuausy.c"

#define SPAN(x) ((sizeof(x) + 7UL) & ~7UL)

unsigned long rdcu_vasy_bytes(void)
{
    return SPAN(vo) + SPAN(chs) + SPAN(ibuf);
}

char *rdcu_vasy_bind(char *at)
{
    rdcu_p_vo = (void *)at;
    at += SPAN(vo);
    rdcu_p_chs = (void *)at;
    at += SPAN(chs);
    rdcu_p_ibuf = (void *)at;
    return at + SPAN(ibuf);
}
