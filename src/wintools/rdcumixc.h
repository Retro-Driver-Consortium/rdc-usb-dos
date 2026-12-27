/* rdcumixc.h - RDCUMIX.EXE's controls and its device list's texts, with no
   Windows call in them (design record 0035, section 6): a volume's scroll bar
   position, a position's volume, the balance kept between the two sides, the
   percentage shown, and a device's line in the list. Shared by RDCUMIX.EXE and
   its host test (tests/wintools/mixtest.c). Written new in rdc-usb-dos, the
   program itself adapted from WINUSB 1.4-pre's src/win/winmix.c; the mappings
   are that file's, its RANGE and its set_value and fill_devices. */
#ifndef RDCUMIXC_H
#define RDCUMIXC_H

#include "rdcuapi.h"

#define MIX_RANGE   100         /* the scroll bar's positions, 0 the top and the loudest */

/* a volume's scroll bar position, 0 to MIX_RANGE, from its louder side (WINUSB's
   rounding; WINUSB read the left side alone, which mix_set's scaling does not match) */
int mix_pos(unsigned long vol);

/* a position's volume for both sides, left | right << 16 */
unsigned long mix_level(int pos);

/* the volume a move to pos makes from old; unless lock is given, the sides keep
   their balance (WINUSB's set_value) */
unsigned long mix_set(unsigned long old, int pos, int lock);

/* a move of a scroll bar: the volume to set, from now, the control's volume as the driver
   answered it just before (another program may have changed it since the bar was drawn);
   step nonzero moves from now's position by that many positions, else to pos; the
   position is brought into the range and put in *at. WINUSB 1.4-pre's winmix.c moved
   from the bar's place and scaled from the value it last read itself: not solved there */
unsigned long mix_scroll(unsigned long now, int step, int pos, int lock, int *at);

/* the percentage a position shows, 0 to 100 */
int mix_percent(int pos);

/* "NN%" into out, zero-ended */
void mix_percent_text(char *out, unsigned size, int pos);

/* "index: name", with " - unplugged" for a device gone, into out, zero-ended,
   cut where it does not fit */
void mix_devline(char *out, unsigned size, int index, const char *name, int gone);

/* the recording source's selector, from what the driver answered (design record 0035,
   section 6): the sources the device offers (RDCU_AS_ bits), the source the driver last
   answered or accepted, and whether the last read of it took. WINUSB 1.4-pre's
   winmix.c (SHA-256 3e47954fbd58218709195fb451f43c15cdfd584ec9952d4fe02cb42e531fffbe;
   load_values and set_source) ignores a failed read and the answer to a change alike:
   not solved there */
struct mix_src {
    unsigned char offered, cur, ok;
};

/* a read of the source: taken (ok) with its value v, or not; returns 1 where it is to
   be asked again on the timer (a read that did not take), whatever the volumes' reads
   did */
int mix_src_read(struct mix_src *s, int ok, unsigned v);

/* a change to the source bit the driver accepted (ok): the source is that one now; a
   refused change leaves the last confirmed source, and the caller reads again */
void mix_src_set(struct mix_src *s, int ok, unsigned bit);

/* the selector shown: the index of the current source among those offered, -1 where it
   is none of them; *count the sources offered; *enable 1 only where the last read took
   and more than one source is offered */
int mix_src_view(const struct mix_src *s, int *count, int *enable);

/* the settings file's save after an accepted change: pending while the last save failed,
   so that the timer asks it again; said once a failure has been told, until a save
   succeeds. mix_save_done takes a save's outcome (ok) and returns 1 where the failure is
   to be told now */
struct mix_save {
    unsigned char pending, said;
};
int mix_save_done(struct mix_save *s, int ok);

struct svl_io;
int mix_write_settings(const struct svl_io *io, const char *path, const char *text, int len);

#endif
