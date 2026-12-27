/* rdcubep.c - the parts of RDCUBEEP.DRV that call nothing of Windows (design
   record 0035, section 6, step S6): the note and frequency arithmetic of the
   voices, the sounding part of a note, the noise notes, the cut of a WIN.INI
   [sounds] value, and the checks of a WAV file's format and length. Shared by
   RDCUBEEP.DRV and its host test, tests/sound/beepmodel.c.

   From WINUSB 1.4-pre's src/win/winbeep.c (SHA-256
   b95c03f0e1dd801932887768e1669f14b2f08ff710db33a974057bdce27f28c2), its lines
   placed by scripts/arrival/sound-ranges.json with record 0035's edits; WINUSB's
   notice is kept in docs/legal-provenance.md. */
#include "rdcubep.h"

static const unsigned long ftab[128] = {
    131UL, 139UL, 147UL, 156UL, 165UL, 175UL, 185UL, 196UL,
    208UL, 220UL, 233UL, 247UL, 262UL, 277UL, 294UL, 311UL,
    330UL, 349UL, 370UL, 392UL, 415UL, 440UL, 466UL, 494UL,
    523UL, 554UL, 587UL, 622UL, 659UL, 698UL, 740UL, 784UL,
    831UL, 880UL, 932UL, 988UL, 1047UL, 1109UL, 1175UL, 1245UL,
    1319UL, 1397UL, 1480UL, 1568UL, 1661UL, 1760UL, 1865UL, 1976UL,
    2093UL, 2217UL, 2349UL, 2489UL, 2637UL, 2794UL, 2960UL, 3136UL,
    3322UL, 3520UL, 3729UL, 3951UL, 4186UL, 4435UL, 4699UL, 4978UL,
    5274UL, 5588UL, 5920UL, 6272UL, 6645UL, 7040UL, 7459UL, 7902UL,
    8372UL, 8870UL, 9397UL, 9956UL, 10548UL, 11175UL, 11840UL, 12544UL,
    13290UL, 14080UL, 14917UL, 15804UL, 16744UL, 17740UL, 18795UL, 19912UL,
    21096UL, 22351UL, 23680UL, 25088UL, 26580UL, 28160UL, 29834UL, 31609UL,
    33488UL, 35479UL, 37589UL, 39824UL, 42192UL, 44701UL, 47359UL, 50175UL,
    53159UL, 56320UL, 59669UL, 63217UL, 66976UL, 70959UL, 75178UL, 79649UL,
    84385UL, 89402UL, 94719UL, 100351UL, 106318UL, 112640UL, 119338UL, 126434UL,
    133952UL, 141918UL, 150356UL, 159297UL, 168769UL, 178805UL, 189437UL, 200702UL,
};

/* MIDI note and pitch bend (+-2 semitones around 8192) of a frequency in Hz */
int bep_freq_note(unsigned long hz, unsigned short *bend)
{
    unsigned long f = hz * 16;
    int n;
    long cents;
    for (n = 0; n < 127 && ftab[n + 1] <= f; n++)
        ;
    if (n < 127 && f - ftab[n] > ftab[n + 1] - f) n++;
    /* cents ~ 1731 * (f - fn) / fn for small differences */
    cents = (long)(((long)f - (long)ftab[n]) * 1731L / (long)ftab[n]);
    if (cents > 100) cents = 100;
    if (cents < -100) cents = -100;
    *bend = (unsigned short)(8192 + cents * 8192L / 200);
    return n;
}

/* the note's length: four quarter notes to the tempo, the dots added, 60 s at most */
long bep_note_len(long tempo, int length, int cdots)
{
    long whole, d, add;
    int k;
    whole = 240000L / tempo;        /* four quarter notes */
    d = add = whole / length;
    for (k = 0; k < cdots; k++) d += (add /= 2);
    if (d > 60000L) d = 60000L;
    return d;
}

/* the sounding part of a note: legato the whole, staccato 3/4, normal 7/8
   (mmsystem.h's S_LEGATO 1 and S_STACCATO 2) */
long bep_gate(long d, int mode)
{
    return mode == 1 ? d : mode == 2 ? d * 3 / 4 : d * 7 / 8;
}

/* SetVoiceNote's MIDI note for a Sound driver note (value 37 is middle C) */
unsigned char bep_note_of(int value, int pitch)
{
    return (unsigned char)(value ? value + 23 + pitch : 0);
}

/* the velocity SetVoiceNote sends: half the voice's volume, 1 at least */
unsigned char bep_velocity(int vol)
{
    return (unsigned char)(vol / 2 ? vol / 2 : 1);
}

/* SetSoundNoise's note for a noise source (mmsystem.h's S_PERIOD512 0 to
   S_WHITEVOICE 7, S_WHITE512 4) */
int bep_noise_note(int source)
{
    return source >= 4 ? 38 + (source - 4) : 42 + source * 2;
}

/* SetVoiceSound's length in ms: a tick's 55 ms, 55 s at most */
unsigned short bep_sound_ms(int duration)
{
    return (unsigned short)(duration > 1000 ? 55000U : duration * 55U);
}

/* whether a WAV file's format is one the driver plays: PCM, 8 or 16 bits, one
   or two channels, its block alignment one frame of channels * (bits / 8)
   (mmsystem.h's WAVE_FORMAT_PCM 1). An alignment the ring does not hold would
   leave wav_fill always short of a whole block and the sound stalled, so it is
   refused here. */
int bep_wav_ok(unsigned short tag, unsigned short align, unsigned short bits, unsigned short channels)
{
    return tag == 1 && (bits == 8 || bits == 16) && channels && channels <= 2 &&
           align == channels * (bits / 8);
}

/* a WAV file's data length: at most the most the driver holds, a whole block */
unsigned long bep_wav_len(unsigned long len, unsigned short align, unsigned long most)
{
    if (len > most) len = most;
    return len - len % align;
}

/* whether a playing WAV sound is over: its device gone (the ring's RDCU_RF_GONE, after
   which the engine moves none of its counters), or every byte sent into the ring and
   played (pos at wr). WINUSB 1.4-pre's winbeep.c (wav_fill) waits for the counters
   alone, so a device removed during a sound leaves it playing for ever: not solved
   there */
int bep_wav_over(unsigned long sent, unsigned long len, unsigned long pos, unsigned long wr, int gone)
{
    if (gone) return 1;
    return sent >= len && (long)(pos - wr) >= 0;
}

/* a WAV chunk's padded length (its data and the pad byte after an odd size), to
   skip past it, and 0 where the chunk cannot be walked: nothing, or its data and
   pad run past what remains of the file. The parser refuses a 0, so a malformed
   file cannot make it seek backwards or walk the same chunk forever (design
   record 0035, section 6). */
unsigned long bep_wav_skip(unsigned long size, unsigned long left)
{
    unsigned long pad = size & 1;
    if (size == 0 || size > left || pad > left - size) return 0;
    return size + pad;
}

/* a WIN.INI [sounds] value cut at its comma: 1 to play it, 0 where it is empty
   or "none" */
int bep_sys_name(char *v)
{
    int i;
    for (i = 0; v[i] && v[i] != ','; i++) ;
    v[i] = 0;
    if (!v[0] || ((v[0] | 0x20) == 'n' && (v[1] | 0x20) == 'o' && (v[2] | 0x20) == 'n' && (v[3] | 0x20) == 'e' && !v[4]))
        return 0;
    return 1;
}

/* RDCU_FN_AUD_DEVS's answer read for the synthesizer (design record 0035, sections 2 and
   6): 1 where the call answered RDCU_E_OK (0) and its list, bytes long, holds a whole entry
   of a device that is there (gone 0) with the built-in synthesizer (RDCU_AC_SYNTH in caps);
   0 for every other answer: the busy refusal (the status left 0xFFFF), RDCU_E_BADFN from a
   DOS driver with no sound calls, RDCU_E_NODEV, an empty list, or no such device. The MIDI
   path is taken only on a 1, so that a beep is never queued where nothing plays it. The
   entry's layout is rdcuapi.h's struct rdcu_auddev (64 bytes, caps at 2, gone at 14), which
   the host test holds these numbers to */
#define DEV_BYTES  64
#define DEV_CAPS   2
#define DEV_GONE   14
#define DEV_SYNTH  0x08
int bep_synth(unsigned short status, const unsigned char *list, unsigned long bytes)
{
    unsigned long i;
    if (status != 0) return 0;
    for (i = 0; i + DEV_BYTES <= bytes; i += DEV_BYTES)
        if ((list[i + DEV_CAPS] & DEV_SYNTH) && !list[i + DEV_GONE]) return 1;
    return 0;
}

/* the playing stream at the driver's Disable (design record 0035, section 3): the close is
   asked until the engine takes it or `most` ms have passed; where it never took, the ring is
   detached from the engine by its header (the host stops a stream whose magic or size
   changed at its next service) and the close is asked again for `most` ms more. The ring
   may be freed only on BEP_CLOSED; on BEP_DETACHED it is kept, never freed, so that nothing
   else is given its memory while Windows runs. The timer, the only other retry, may be
   killed after either: the engine owns the ring no longer, or no longer reads it. */
unsigned short bep_ask(const struct bep_call *k, unsigned long most)
{
    unsigned long t0 = k->ms(k->c);
    unsigned short st;
    while ((st = k->call(k->c)) == 0xFFFF)
        if (k->ms(k->c) - t0 >= most) break;
    return st;
}

/* the channels this driver sounds on: the four voices, the percussion channel of the noise
   and MessageBeep's channel; each is given All Sound Off (controller 120) and All Notes
   Off (123), so that no note it started outlives it */
static const unsigned char bep_chans[6] = { 0, 1, 2, 3, 9, 14 };

/* the i-th of the twelve silencing messages (0 to 11): All Sound Off, then All Notes Off,
   on each channel in turn */
static unsigned long bep_quiet(int i)
{
    return 0xB0UL | bep_chans[i / 2] | ((i & 1 ? 123UL : 120UL) << 8);
}

int bep_silence(const struct bep_midi *m, unsigned long most)
{
    unsigned long t0 = m->ms(m->c);
    int i;
    for (i = 0; i < BEP_SILENCE; i++)
        while (m->send(m->c, bep_quiet(i)) == 0xFFFF)
            if (m->ms(m->c) - t0 >= most) return i;
    return BEP_SILENCE;
}

/* the MIDI out queue (design record 0035, section 6). A message put into a full queue
   would be lost, and a lost note-off leaves its note sounding with nothing left to end it:
   so a full queue drops everything it holds and owes the channels their silence, which the
   flush sends before anything queued after it */
void bep_q_put(struct bep_q *q, unsigned long msg)
{
    unsigned char n = (unsigned char)((q->t + 1) % BEP_QN);
    if (n == q->h) {
        q->h = q->t;
        q->quiet = 1;
        q->qi = 0;
        n = (unsigned char)((q->t + 1) % BEP_QN);
    }
    q->m[q->t] = msg;
    q->t = n;
}

int bep_q_flush(struct bep_q *q, unsigned short (*send)(void *c, unsigned long msg), void *c)
{
    while (q->quiet) {
        if (send(c, bep_quiet(q->qi)) == 0xFFFF) return 0;
        if (++q->qi == BEP_SILENCE) {
            q->quiet = 0;
            q->qi = 0;
        }
    }
    while (q->h != q->t) {
        if (send(c, q->m[q->h]) == 0xFFFF) return 0;
        q->h = (unsigned char)((q->h + 1) % BEP_QN);
    }
    return 1;
}

static unsigned long bep_bend(int ch, unsigned short b)
{
    return 0xE0UL | (unsigned long)ch | ((unsigned long)(b & 0x7F) << 8) | ((unsigned long)((b >> 7) & 0x7F) << 16);
}

int bep_entry_on(unsigned long *out, int ch, int sound, unsigned char note, unsigned char vel, unsigned short bend)
{
    int n = 0;
    out[n++] = bep_bend(ch, sound ? bend : 8192);
    if (note)
        out[n++] = 0x90UL | (unsigned long)ch | ((unsigned long)note << 8) | ((unsigned long)vel << 16);
    return n;
}

int bep_entry_off(unsigned long *out, int ch, unsigned char sounding)
{
    int n = 0;
    if (sounding)
        out[n++] = 0x80UL | (unsigned long)ch | ((unsigned long)sounding << 8) | (64UL << 16);
    out[n++] = bep_bend(ch, 8192);
    return n;
}

int bep_q_idle(const struct bep_q *q)
{
    return q->h == q->t && !q->quiet;
}

int bep_queue_done(int queues_empty, const struct bep_q *q)
{
    return queues_empty && bep_q_idle(q);
}

int bep_shutdown(const struct bep_life *l, unsigned long most)
{
    unsigned long t0 = l->ms(l->c);
    while (!l->close(l->c))
        if (l->ms(l->c) - t0 >= most) {
            l->detach(l->c);
            t0 = l->ms(l->c);
            while (!l->close(l->c))
                if (l->ms(l->c) - t0 >= most) return BEP_DETACHED;
            return BEP_CLOSED;
        }
    return BEP_CLOSED;
}
