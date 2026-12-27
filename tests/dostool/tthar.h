/* tthar.h - the checks of the DOS tool's host test (tests/dostool/tooltest.c), shared
   with the arrived decoder vectors (trvec.c): CHECK counts a check and says a failure
   with its file and line.

   Written new in rdc-usb-dos (design record 0012, section 11); test code, not a driver
   of this project. */
#ifndef TTHAR_H
#define TTHAR_H

void tt_check(int cond, const char *what, const char *file, int line);
#define CHECK(cond, what) tt_check(((cond) != 0), (what), __FILE__, __LINE__)

#endif
