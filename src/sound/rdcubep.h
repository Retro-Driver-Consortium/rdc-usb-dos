/* rdcubep.h - the declarations of the parts of RDCUBEEP.DRV that call nothing of
   Windows (design record 0035, section 6, step S6): src/sound/rdcubep.c's
   functions, shared by the driver and its host test, tests/sound/beepmodel.c.
   Included by the driver (16-bit, large model) and by the build host's test
   (32-bit), so it uses C's own types only and includes no header. */
#ifndef RDCUBEP_H
#define RDCUBEP_H

int bep_freq_note(unsigned long hz, unsigned short *bend);
long bep_note_len(long tempo, int length, int cdots);
long bep_gate(long d, int mode);
unsigned char bep_note_of(int value, int pitch);
unsigned char bep_velocity(int vol);
int bep_noise_note(int source);
unsigned short bep_sound_ms(int duration);
int bep_sys_name(char *v);
int bep_wav_ok(unsigned short tag, unsigned short align, unsigned short bits, unsigned short channels);
unsigned long bep_wav_len(unsigned long len, unsigned short align, unsigned long most);
unsigned long bep_wav_skip(unsigned long size, unsigned long left);
int bep_wav_over(unsigned long sent, unsigned long len, unsigned long pos, unsigned long wr, int gone);
int bep_synth(unsigned short status, const unsigned char *list, unsigned long bytes);

/* the driver's part at Disable: close asks AC_CLOSE once (1 where the engine answered,
   0 for the busy refusal), detach changes the ring's header, ms is the clock */
struct bep_life {
    int (*close)(void *c);
    void (*detach)(void *c);
    unsigned long (*ms)(void *c);
    void *c;
};
/* a call the engine may refuse as busy (the request's status left 0xFFFF), asked again until
   it answers or `most` ms pass: its answer, or 0xFFFF where it stayed busy */
struct bep_call {
    unsigned short (*call)(void *c);
    unsigned long (*ms)(void *c);
    void *c;
};
unsigned short bep_ask(const struct bep_call *k, unsigned long most);

/* the channels this driver sounds on silenced at Disable, each message sent until the
   engine answers it, all within `most` ms: the count answered, 12 where all were */
struct bep_midi {
    unsigned short (*send)(void *c, unsigned long msg);
    unsigned long (*ms)(void *c);
    void *c;
};
#define BEP_SILENCE  12
int bep_silence(const struct bep_midi *m, unsigned long most);

/* the MIDI out queue: bep_q_put with interrupts off; bep_q_flush from the timer, each
   message sent until a busy refusal (the rest kept for the next tick): 1 where the queue is
   empty after it. A full queue drops what it holds and owes every channel its silence
   (the twelve messages of bep_silence), sent before anything put after it */
#define BEP_QN       64
struct bep_q {
    unsigned long m[BEP_QN];
    volatile unsigned char h, t;
    volatile unsigned char quiet, qi;   /* the silence owed, and its next message */
};
void bep_q_put(struct bep_q *q, unsigned long msg);
/* 1 where nothing is queued and no silence owed: every message the voices made answered */
int bep_q_idle(const struct bep_q *q);
/* WaitSoundState's S_QUEUEEMPTY, running or stopped: the voices' queues empty and every
   message they made, StopSound's note-offs included, answered */
int bep_queue_done(int queues_empty, const struct bep_q *q);

/* a voice entry's MIDI messages into out (at most two each), their count. At its start the
   pitch bend is set every time, the entry's own for a frequency (sound), the centre (8192)
   for a note, then the note-on where there is a note; at its end the note-off where a note
   still sounds, then the bend back to the centre every time, so that no entry's bend
   outlives it */
int bep_entry_on(unsigned long *out, int ch, int sound, unsigned char note, unsigned char vel, unsigned short bend);
int bep_entry_off(unsigned long *out, int ch, unsigned char sounding);
int bep_q_flush(struct bep_q *q, unsigned short (*send)(void *c, unsigned long msg), void *c);

#define BEP_CLOSED   0          /* the engine took the close: the ring may be freed */
#define BEP_DETACHED 1          /* it never did: the ring's header changed, the ring kept */
int bep_shutdown(const struct bep_life *l, unsigned long most);

#endif
