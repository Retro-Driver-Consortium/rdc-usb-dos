/* rdcuvaen.c - the sound engine (rdc-usb-function-drivers' rdcuauen.c) as the
   enhanced mode sound part compiles it: its streams and mixing buffers are not
   zero data of the image, which Windows 3.0 counts against what it can load,
   but part of one block of pages the part takes at its start (rdcuvsnd.c).
   Each name keeps the engine's own declaration, as a pointer to it. None of
   them is read by a controller, which takes the class's own buffers, so the
   block needs no alignment beyond a page's and no contiguity.

   Written new in rdc-usb-dos; not from WINUSB. */
/* the engine's headers first: a name below may be a parameter's in one of them */
#include "rdcuauen.h"
#define streams (*rdcu_p_streams)
#define acc     (*rdcu_p_acc)
#define tin     (*rdcu_p_tin)
#define tout    (*rdcu_p_tout)
#include "rdcuauen.c"

#define SPAN(x) ((sizeof(x) + 7UL) & ~7UL)

unsigned long rdcu_vaen_bytes(void)
{
    return SPAN(streams) + SPAN(acc) + SPAN(tin) + SPAN(tout);
}

/* The buffers at at; the first byte after them. */
char *rdcu_vaen_bind(char *at)
{
    rdcu_p_streams = (void *)at;
    at += SPAN(streams);
    rdcu_p_acc = (void *)at;
    at += SPAN(acc);
    rdcu_p_tin = (void *)at;
    at += SPAN(tin);
    rdcu_p_tout = (void *)at;
    return at + SPAN(tout);
}
