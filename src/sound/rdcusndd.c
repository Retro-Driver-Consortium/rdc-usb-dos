/* rdcusndd.c - the parts of RDCUSND.DRV that call nothing of Windows (design
   record 0035, section 6, step S5): the check of a wave format, the size of a
   stream's ring, a stream's position, MIDI running status and the messages that
   silence a MIDI stream, the count of whole device entries in the driver's
   answer, the close of a stream at the driver's end, the engine's answer read as
   taken, busy or failed, the transaction gate that keeps the timer out of a call,
   the queue of short MIDI messages a busy engine kept, and the device a MIDI
   stream sends to. Shared by RDCUSND.DRV and its host test,
   tests/sound/sndmodel.c.

   From WINUSB 1.4-pre's src/win/winsound.c (SHA-256
   bf5f05695c7503ea2ba17345d048ad7c1889856c3ec964d2f1fca47bfd7620af), its lines
   placed by scripts/arrival/sound-ranges.json with record 0035's edits; WINUSB's
   notice is kept in docs/legal-provenance.md. */
#include "rdcusndd.h"

/* a wave format the driver takes (winsound.c's check_format): PCM or IEEE float,
   8, 16, 24 or 32 bits, float only at 32, one to eight channels, 2 kHz to
   192 kHz, its block alignment one frame of channels * (bits / 8). An alignment
   the ring does not hold would leave a whole frame never copied. */
int snd_format_ok(unsigned short tag, unsigned short bits, unsigned short channels,
                  unsigned long rate, unsigned short align)
{
    if (tag != 1 && tag != 3) return 0;                 /* WAVE_FORMAT_PCM, WAVE_FORMAT_IEEE_FLOAT */
    if (tag == 3 && bits != 32) return 0;
    if (bits != 8 && bits != 16 && bits != 24 && bits != 32) return 0;
    if (!channels || channels > 8) return 0;
    if (rate < 2000UL || rate > 192000UL) return 0;
    if (align != channels * (bits / 8)) return 0;
    return 1;
}

/* the ring's data bytes (winsound.c's wave_open): about 250 ms of the stream,
   8 to 60 KB, a whole frame */
unsigned long snd_ring_size(unsigned long rate, unsigned short align)
{
    unsigned long size;
    if (!align) return 0;
    size = rate * align / 4;
    if (size < 8192UL) size = 8192UL;
    if (size > 61440UL) size = 61440UL;
    return size - size % align;
}

/* a stream's position (winsound.c's getpos): in samples, milliseconds or bytes,
   the type answered being MMTIME's; the count is of bytes played or recorded */
int snd_position(unsigned long wtype, unsigned long bytes, unsigned short align,
                 unsigned long rate, unsigned long *value)
{
    unsigned long frame;
    if (wtype == SND_T_SAMPLES) {
        *value = bytes / align;
        return SND_T_SAMPLES;
    }
    if (wtype == SND_T_MS) {
        frame = bytes / align;
        *value = frame / rate * 1000 + frame % rate * 1000 / rate;
        return SND_T_MS;
    }
    *value = bytes;
    return SND_T_BYTES;
}

/* a short MIDI message with running status (winsound.c's midi_short): a status
   byte sets the running status (F0h to F7h clear it, real-time bytes keep it); a
   data byte takes the status before it, and with none is not a message (0) */
unsigned long snd_running(unsigned char *status, unsigned long msg)
{
    unsigned char b0 = (unsigned char)(msg & 0xFF);
    if (b0 & 0x80) {
        if (b0 < 0xF0) *status = b0;
        else if (b0 < 0xF8) *status = 0;
    } else {
        if (!*status) return 0;
        msg = (msg << 8) | *status;
    }
    return msg;
}

/* the i-th of the 32 messages a MIDI stream is silenced with: All Sound Off
   (controller 120), then All Notes Off (123), on each channel in turn */
unsigned long snd_alloff(int i)
{
    return 0xB0UL | (unsigned long)(i / 2) | ((unsigned long)(i & 1 ? 123UL : 120UL) << 8);
}

/* how many whole device entries the driver's answer holds (winsound.c's merge):
   retlen its bytes, room what its buffer holds */
unsigned long snd_devcount(unsigned long retlen, unsigned long room)
{
    unsigned long n = retlen / 64;
    if (n > room / 64) n = room / 64;
    return n;
}

/* the close of an open stream at the driver's end. WINUSB 1.4-pre's winsound.c
   frees the ring as it frees the request block, whatever became of an open
   stream (DRV_FREE); here the engine's close is asked first, and a ring it
   never let go is detached by its header and kept (design record 0035, section
   3, "Windows' standard mode"). */
int snd_shutdown(const struct snd_life *l, unsigned long most)
{
    unsigned long t0 = l->ms(l->c);
    while (!l->close(l->c))
        if (l->ms(l->c) - t0 >= most) {
            l->detach(l->c);
            t0 = l->ms(l->c);
            while (!l->close(l->c))
                if (l->ms(l->c) - t0 >= most) return SND_DETACHED;
            return SND_CLOSED;
        }
    return SND_CLOSED;
}

/* the engine's answer (design record 0035, section 6): 0 taken; 0xFFFF, the call
   refused as busy (the request block left untouched) or not delivered by DPMI,
   asked again; anything else a failure the call will not get past. RDCU_E_BUSY is
   5, which a path answering the block's status itself may give in place of 0xFFFF */
int snd_result(unsigned long status)
{
    if (status == 0) return SND_TAKEN;
    if (status == 0xFFFFUL || status == 5UL) return SND_AGAIN;
    return SND_FAILED;
}

/* a long MIDI message's bytes taken, advanced only by a chunk the engine took */
unsigned long snd_taken(unsigned long done, unsigned long n, unsigned long status)
{
    return snd_result(status) == SND_TAKEN ? done + n : done;
}

/* the engine's device a MIDI stream sends to: FFh the synthesizer, else its own */
unsigned char snd_midi_dev(unsigned char id, unsigned char ctl)
{
    return ctl == 1 ? 0xFF : id;
}

void snd_xact_begin(struct snd_xact *x)
{
    x->depth++;
}

/* the timer's way in: only a gate nobody holds is taken; a held one is left alone */
int snd_xact_try(struct snd_xact *x)
{
    if (x->depth) return 0;
    x->depth = 1;
    return 1;
}

void snd_xact_end(struct snd_xact *x)
{
    if (x->depth > 0) x->depth--;
}

int snd_xact_held(const struct snd_xact *x)
{
    return x->depth > 0;
}

int snd_mq_put(struct snd_mq *q, unsigned long msg)
{
    if (q->n >= SND_MQN) return 0;
    q->m[(q->h + q->n) % SND_MQN] = msg;
    q->n++;
    return 1;
}

/* one message at the queue's head: sent, and on SND_TAKEN advanced; on a
   refusal for good the whole queue is dropped, since nothing after it could
   be sent either */
static int mq_one(struct snd_mq *q, unsigned short (*send)(void *c, unsigned long msg), void *c)
{
    int r = snd_result(send(c, q->m[q->h]));
    if (r == SND_TAKEN) {
        q->h = (unsigned short)((q->h + 1) % SND_MQN);
        q->n--;
    } else if (r == SND_FAILED) {
        q->h = 0;
        q->n = 0;
        q->ahead = 0;
    }
    return r;
}

int snd_mq_flush(struct snd_mq *q, unsigned short (*send)(void *c, unsigned long msg), void *c)
{
    while (q->n) {
        int r = mq_one(q, send, c);
        if (r == SND_TAKEN) continue;
        if (r == SND_AGAIN) return SND_AGAIN;
        return SND_FAILED;
    }
    return SND_TAKEN;
}

/* the messages counted by q->ahead are sent first, so the long message in hand
   does not overtake a message accepted earlier */
int snd_mq_ahead(struct snd_mq *q, unsigned short (*send)(void *c, unsigned long msg), void *c)
{
    while (q->ahead) {
        int r = mq_one(q, send, c);
        if (r == SND_TAKEN) {
            q->ahead--;
            continue;
        }
        if (r == SND_AGAIN) return SND_AGAIN;
        return SND_FAILED;
    }
    return SND_TAKEN;
}

int snd_midi_more(const void *lh, unsigned long done, unsigned long len)
{
    return lh != 0 && done < len;
}

int snd_wave_fill(int preset)
{
    return !preset;
}

/* a control's answer noted (design record 0035, section 6.1): the one place that
   changes started, preset and pctl after an engine call. Returns 1 for a refusal
   for good, which clears every owed control (R6). */
static int w_answer(struct snd_wctl *s, int cmd, int r)
{
    if (r == SND_FAILED) {
        s->preset = 0;
        s->pctl = 0;
        return 1;
    }
    if (cmd == SND_CTL_RESET) {
        s->preset = (unsigned char)(r == SND_AGAIN);
    } else if (cmd == SND_CTL_START) {
        s->pctl = (unsigned char)(r == SND_AGAIN ? SND_CTL_START : 0);
        if (r == SND_TAKEN) s->started = 1;
    } else if (cmd == SND_CTL_PAUSE) {
        s->pctl = (unsigned char)(r == SND_AGAIN ? SND_CTL_PAUSE : 0);
        if (r == SND_TAKEN) s->started = 0;
    }
    return 0;
}

/* a START wanted: nothing to ask of a stream running (an owed PAUSE is dropped,
   the engine never paused it), nothing while a RESET is owed (R1: noted only) */
static int w_want_start(struct snd_wctl *s)
{
    if (s->pctl == SND_CTL_PAUSE) s->pctl = 0;
    if (s->started) return 0;
    if (s->preset) {
        s->pctl = SND_CTL_START;
        return 0;
    }
    return SND_CTL_START;
}

/* a pause or stop wanted: a running stream is asked to pause, a stream not
   running drops a START owed (R5) */
static int w_want_pause(struct snd_wctl *s)
{
    s->paused = 1;
    if (s->started) return SND_CTL_PAUSE;
    if (s->pctl == SND_CTL_START) s->pctl = 0;
    return 0;
}

int snd_w_op(struct snd_wctl *s, unsigned char *gone, int op, snd_send_fn send, void *c)
{
    int cmd = 0, r;
    if (op == SND_OP_RESET) {
        /* R2: everything before it is void; a gone stream is still reset */
        s->started = 0;
        s->paused = 0;
        s->pctl = 0;
        cmd = SND_CTL_RESET;
    } else if (*gone) {
        return SND_NOCALL;
    } else if (op == SND_OP_DATA) {
        if (!s->paused) cmd = w_want_start(s);
    } else if (op == SND_OP_RESTART) {
        if (s->paused) {
            s->paused = 0;
            cmd = w_want_start(s);
        }
    } else if (op == SND_OP_START) {
        s->paused = 0;
        cmd = w_want_start(s);
    } else if (op == SND_OP_PAUSE || op == SND_OP_STOP) {
        cmd = w_want_pause(s);
    }
    if (!cmd) return SND_NOCALL;
    r = snd_result(send(c, cmd));
    if (w_answer(s, cmd, r)) *gone = 1;
    return r;
}

int snd_w_tick(struct snd_wctl *s, unsigned char *gone, snd_send_fn send, void *c)
{
    int flags = 0, cmd, r;
    if (*gone) {
        s->preset = 0;
        s->pctl = 0;
        return 0;
    }
    if (s->preset) {
        r = snd_result(send(c, SND_CTL_RESET));
        if (w_answer(s, SND_CTL_RESET, r)) {
            *gone = 1;
            return SND_TK_FAIL;
        }
        if (r == SND_TAKEN) flags |= SND_TK_RESET;
        if (s->preset) return flags;            /* R1: nothing else while it is owed */
    }
    cmd = s->pctl;                              /* I2: a START owed is never on a paused stream */
    if (cmd) {
        r = snd_result(send(c, cmd));
        if (w_answer(s, cmd, r)) {
            *gone = 1;
            flags |= SND_TK_FAIL;
        }
    }
    return flags;
}

void snd_w_autostart(struct snd_wctl *s, unsigned char gone, int qn)
{
    if (!gone && !s->started && !s->paused && !s->preset && !s->pctl && qn)
        s->pctl = SND_CTL_START;
}

int snd_buf_done(unsigned long pos, unsigned long taken, unsigned long qend, int more)
{
    if ((long)(pos - qend) >= 0) return 1;
    return more && (long)(taken - qend) >= 0;
}

int snd_stalled(unsigned *idle, unsigned long *last, unsigned long pos, int owed)
{
    if (!owed || pos != *last) {
        *last = pos;
        *idle = 0;
        return 0;
    }
    return ++*idle >= SND_STALL_TICKS;
}

int snd_w_taking(const struct snd_wctl *s, unsigned char gone)
{
    return gone || (s->started && !s->paused);
}
