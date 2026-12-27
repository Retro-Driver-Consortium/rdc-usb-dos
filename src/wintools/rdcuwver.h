/* rdcuwver.h - which Windows has topmost windows (design record 0014, section 1).

   Written new in rdc-usb-dos. Windows 3.1's WS_EX_TOPMOST and HWND_TOPMOST are not in
   Windows 3.0, where SetWindowPos takes HWND_TOPMOST (-1) for a window's handle. The
   argument is the low word of GetVersion: the major version in its low byte, the minor
   one in its high byte (3.0 is 0003h, 3.10 is 0A03h). No Windows header is needed, so
   tests/wintools/wvertest.c builds it alone. */

static int rdcu_has_topmost(unsigned ver)
{
    unsigned major = ver & 0xFF, minor = (ver >> 8) & 0xFF;
    return major > 3 || (major == 3 && minor >= 10);
}
