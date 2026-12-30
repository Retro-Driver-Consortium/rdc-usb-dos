/* rdcusndd.h - the declarations of the parts of RDCUSND.DRV that call nothing of
   Windows (design record 0035, section 6, step S5): src/sound/rdcusndd.c's
   functions, shared by the driver and its host test, tests/sound/sndmodel.c.
   Included by the driver (16-bit, large model) and by the build host's test
   (32-bit), so it uses C's own types only and includes no header. */
#ifndef RDCUSNDD_H
#define RDCUSNDD_H

/* MMTIME's wType values the driver answers: mmsystem.h's TIME_MS, TIME_SAMPLES
   and TIME_BYTES */
#define SND_T_MS        1
#define SND_T_SAMPLES   2
#define SND_T_BYTES     4

/* the messages one MIDI stream is silenced with: All Sound Off and All Notes Off
   on each of the sixteen channels */
#define SND_SILENCE     32

/* RDCU_FN_AUD_CTL's controls, rdcuapi.h's RDCU_AC_ values */
#define SND_CTL_START   1
#define SND_CTL_PAUSE   2
#define SND_CTL_RESET   3
#define SND_CTL_CLOSE   4

int snd_format_ok(unsigned short tag, unsigned short bits, unsigned short channels,
                  unsigned long rate, unsigned short align);
unsigned long snd_ring_size(unsigned long rate, unsigned short align);
int snd_position(unsigned long wtype, unsigned long bytes, unsigned short align,
                 unsigned long rate, unsigned long *value);
unsigned long snd_running(unsigned char *status, unsigned long msg);
unsigned long snd_alloff(int i);
unsigned long snd_devcount(unsigned long retlen, unsigned long room);

/* the engine's answer, as every call of RDCUSND.DRV reads it (design record 0035,
   section 6): SND_TAKEN for RDCU_E_OK; SND_AGAIN for 0xFFFF, the call refused as
   busy or not delivered, which is asked again; SND_FAILED for any other answer,
   which the call will not get past. The DOS driver refuses with RDCU_E_BUSY and
   leaves the request block untouched, so a busy call is seen as 0xFFFF here. */
#define SND_TAKEN   0
#define SND_AGAIN   1
#define SND_FAILED  2
int snd_result(unsigned long status);

/* a long MIDI message's bytes the engine has taken: a chunk it refused leaves the
   count as it was, so the next attempt sends those bytes again, never past a gap */
unsigned long snd_taken(unsigned long done, unsigned long n, unsigned long status);

/* the engine's device a MIDI stream sends to: FFh the synthesizer (rdcuapi.h's
   RDCU_FN_AUD_MIDI), else the device's own id, which the mixer calls keep */
unsigned char snd_midi_dev(unsigned char id, unsigned char ctl);

/* the transaction gate: one call of the DOS driver, its request made, sent and its
   answer read, and the timer's service of the streams exclude each other. The
   program holds the gate with begin and end; the timer only tries it, and serves
   nothing while it is held, so no request is overwritten under another caller's
   hands. A nested begin is counted: a callback into the driver keeps the timer out
   until the outermost end. */
struct snd_xact {
    int depth;
};
void snd_xact_begin(struct snd_xact *x);
int snd_xact_try(struct snd_xact *x);
void snd_xact_end(struct snd_xact *x);
int snd_xact_held(const struct snd_xact *x);

/* the short MIDI messages waiting for the engine, in order: put by a program with
   interrupts off, sent by the timer. A message the engine refuses as busy is kept
   at the queue's head for the next tick; a permanent refusal drops the queue, since
   nothing after it could be sent either. A full queue refuses the put (0), so a
   program is told rather than losing a message silently. `ahead` counts the
   messages at the head that were accepted before the long message in hand and
   must be sent before it. */
#define SND_MQN 64
struct snd_mq {
    unsigned long m[SND_MQN];
    unsigned short h, n, ahead;
};
int snd_mq_put(struct snd_mq *q, unsigned long msg);
int snd_mq_flush(struct snd_mq *q, unsigned short (*send)(void *c, unsigned long msg), void *c);
/* the messages counted by `ahead` are sent first, so the long message in hand
   does not overtake a message accepted earlier */
int snd_mq_ahead(struct snd_mq *q, unsigned short (*send)(void *c, unsigned long msg), void *c);

/* whether a long MIDI message still has a chunk to send: a header in hand and
   bytes not yet taken. A caller that lost the header to the timer's MOM_DONE
   (lh is NULL) has none to send and must not read the header. */
int snd_midi_more(const void *lh, unsigned long done, unsigned long len);

/* whether a playback stream copies new queued data into its ring now: not while
   a RESET the engine refused as busy is waiting, because that RESET, once the
   engine takes it, discards the ring; data copied before it is lost and never
   recopied. */
int snd_wave_fill(int preset);

/* ---- the control state of one wave stream (design record 0035, section 6.1) ----
   One state machine decides every control (START, PAUSE, RESET) the driver asks
   the DOS driver for a wave stream, for the application's calls and for the
   timer alike, so that no interleaving of calls, refusals as busy and ticks can
   reorder them. The state is
     started  the engine runs the stream: set by a START it took, cleared by a
              PAUSE it took or by a RESET asked (the RESET is to stop it)
     paused   the application paused (playback) or stopped (recording); a START
              is not asked of the engine while it is set
     preset   a RESET the engine refused as busy is owed
     pctl     a START or PAUSE the engine refused as busy is owed (0 none)
   and gone (the engine refused for good, or the device went) is the driver's
   byte, given to each call. Every control of a wave stream but CLOSE and the
   RESET of the driver's own shutdown (shut_all, which holds the gate and ends
   with the stream's removal) goes through this machine. The rules:
     R1 nothing is asked of the engine while a RESET is owed except that RESET:
        a START wanted then is only noted in pctl, and the timer asks it after
        the RESET was taken
     R2 a RESET asked drops every owed control and the started and paused marks
     R3 started follows the engine's answers only: a START taken sets it, a PAUSE
        taken clears it, a refused control changes nothing of it; a RESET asked
        clears it (R2)
     R4 at most one START or PAUSE is owed (pctl: wanted and not yet taken, as
        refused as busy or deferred behind a RESET), the last wanted, besides an
        owed RESET
     R5 a pause or stop drops a START still owed; a start drops a PAUSE still owed
     R6 a refusal for good clears every owed control and sets gone
   The invariants, held after every call and every tick:
     I1 preset implies not started and pctl is not PAUSE
     I2 pctl START implies not started and not paused
     I3 pctl PAUSE implies started */
struct snd_wctl {
    unsigned char started, paused, preset, pctl;
};

/* the operations of the application */
#define SND_OP_DATA     1   /* playback: data queued, the stream starts on it */
#define SND_OP_RESTART  2   /* playback: restart after a pause */
#define SND_OP_PAUSE    3   /* playback: pause */
#define SND_OP_START    4   /* recording: start */
#define SND_OP_STOP     5   /* recording: stop */
#define SND_OP_RESET    6   /* either: reset */

/* the engine's call of a control: its answer, as the DOS driver gave it */
typedef unsigned short (*snd_send_fn)(void *c, int cmd);

/* no control was asked of the engine for the operation */
#define SND_NOCALL  3

/* an operation of the application: the control it wants is asked of the engine
   at once, unless R1 holds it; the answer is noted. Returns snd_result's value
   of the call made, or SND_NOCALL where none was (the operation was a no-op, was
   noted for the timer, or the stream is gone). A refusal for good sets *gone. */
int snd_w_op(struct snd_wctl *s, unsigned char *gone, int op, snd_send_fn send, void *c);

/* the timer's service: the owed RESET asked first, the owed START or PAUSE only
   once no RESET is owed; the flags say what happened */
#define SND_TK_RESET    1   /* a RESET was taken: the ring's position is read again */
#define SND_TK_FAIL     2   /* a control was refused for good: *gone is set */
int snd_w_tick(struct snd_wctl *s, unsigned char *gone, snd_send_fn send, void *c);

/* playback begins of its own accord once there is data: after the timer's
   service of the ring, a START is owed for a stream not started and not paused,
   with data queued and no RESET owed */
void snd_w_autostart(struct snd_wctl *s, unsigned char gone, int qn);

/* whether a recording stream takes data now: running and not stopped, or gone
   (the buffers are returned) */
int snd_w_taking(const struct snd_wctl *s, unsigned char gone);

/* whether a playback buffer that ends at qend of the ring's bytes is done. pos is what
   the device has played, taken what it has taken from the ring, which leads pos by what
   is still on its way. A buffer with another queued behind it is returned when taken, so
   that a program that feeds small buffers can refill in time; the last one queued only
   when played, so that a program that stops at "done" loses nothing. */
int snd_buf_done(unsigned long pos, unsigned long taken, unsigned long qend, int more);

/* one timer tick of a wave stream's position: owed is nonzero while buffers
   wait for it to move. After SND_STALL_TICKS ticks without a move the answer is
   nonzero and the stream is ended as a removed device's is, its buffers
   returned: no program, and not Windows at its end, waits for ever on a stream
   that does not run. Ticks and not time: ticks that do not come are not counted. */
#define SND_STALL_TICKS 100
int snd_stalled(unsigned *idle, unsigned long *last, unsigned long pos, int owed);

/* an open wave stream at the driver's end: the close is asked until the engine
   takes it or `most` ms pass; where it never does, the ring's header is changed,
   which stops the stream at the host's next service, and the close asked again
   for `most` ms. The ring is this driver's memory only on SND_CLOSED; on
   SND_DETACHED it is kept, never freed. */
#define SND_CLOSED      0
#define SND_DETACHED    1
struct snd_life {
    int (*close)(void *c);
    void (*detach)(void *c);
    unsigned long (*ms)(void *c);
    void *c;
};
int snd_shutdown(const struct snd_life *l, unsigned long most);

#endif
