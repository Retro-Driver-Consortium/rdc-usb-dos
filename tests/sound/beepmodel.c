/* beepmodel.c - the host test of src/sound/rdcubep.c (design record 0035,
   section 6, step S6): the note and frequency arithmetic, the sounding part of
   a note, the velocity, the noise notes, the [sounds] value's cut and test, and
   the checks of a WAV file's format and length, the synthesizer read from the
   device list (RDCU_E_BADFN, RDCU_E_NODEV, the busy refusal, an empty list, a
   device gone, no synthesizer), and Disable's close of a playing stream (a close
   refused at first, and refused past the deadline), fed fixed values, each answer
   compared with what it must be. Built for the build host and run; its altered
   copies by tests/sound/bepalter.py, each of which must fail. Exit code 0 when
   every check passes. Test code. */
#include <stdio.h>
#include <string.h>
#include "rdcubep.h"
#include "../../src/include/rdcuapi.h"

static int checks, fails;

static void ck(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s\n", what);
    }
}

static void name(char *v, int want, const char *after, const char *what)
{
    ck(bep_sys_name(v) == want && strcmp(v, after) == 0, what);
}

/* RDCU_FN_AUD_DEVS's list: n entries of struct rdcu_auddev, each with its caps and gone */
static unsigned char devs[4 * RDCU_AUDDEV_BYTES];

static unsigned long dev_list(int n, const unsigned char *caps, const unsigned char *gone)
{
    int i;
    memset(devs, 0, sizeof(devs));
    for (i = 0; i < n; i++) {
        devs[i * RDCU_AUDDEV_BYTES + RDCU_AUDDEV_ID] = (unsigned char)(i + 1);
        devs[i * RDCU_AUDDEV_BYTES + RDCU_AUDDEV_CAPS] = caps[i];
        devs[i * RDCU_AUDDEV_BYTES + RDCU_AUDDEV_GONE] = gone[i];
    }
    return (unsigned long)n * RDCU_AUDDEV_BYTES;
}

/* the driver at Disable, modelled: the engine refuses `refuse` closes (busy), then takes
   one; every close and the detach counted, with the clock at the detach; the clock goes on
   by `step` ms at each look */
struct life_model {
    unsigned long refuse, closes, detaches, now, step, detach_at;
};

static int m_close(void *c)
{
    struct life_model *m = c;
    m->closes++;
    if (m->refuse) {
        m->refuse--;
        return 0;
    }
    return 1;
}

static void m_detach(void *c)
{
    struct life_model *m = c;
    m->detaches++;
    m->detach_at = m->now;
}

static unsigned long m_ms(void *c)
{
    struct life_model *m = c;
    unsigned long t = m->now;
    m->now += m->step;
    return t;
}

/* a call the engine refuses `refuse` times as busy and then answers with `answer`; MIDI
   messages kept as they are answered */
struct ask_model {
    unsigned long refuse, calls, now, step;
    unsigned short answer;
    unsigned long sent[16];
    int nsent;
};

static unsigned short a_call(void *c)
{
    struct ask_model *m = c;
    m->calls++;
    if (m->refuse) {
        m->refuse--;
        return 0xFFFF;
    }
    return m->answer;
}

static unsigned short a_send(void *c, unsigned long msg)
{
    struct ask_model *m = c;
    m->calls++;
    if (m->refuse) {
        m->refuse--;
        return 0xFFFF;
    }
    if (m->nsent < 16) m->sent[m->nsent++] = msg;
    return m->answer;
}

static unsigned long a_ms(void *c)
{
    struct ask_model *m = c;
    unsigned long t = m->now;
    m->now += m->step;
    return t;
}

static unsigned short run_ask(struct ask_model *m, unsigned long refuse, unsigned short answer)
{
    struct bep_call k;
    memset(m, 0, sizeof(*m));
    m->refuse = refuse;
    m->answer = answer;
    m->step = 10;
    k.call = a_call;
    k.ms = a_ms;
    k.c = m;
    return bep_ask(&k, 1000);
}

static int run_silence(struct ask_model *m, unsigned long refuse, unsigned short answer)
{
    struct bep_midi k;
    memset(m, 0, sizeof(*m));
    m->refuse = refuse;
    m->answer = answer;
    m->step = 10;
    k.send = a_send;
    k.ms = a_ms;
    k.c = m;
    return bep_silence(&k, 1000);
}

/* the engine behind the MIDI queue: busy while `busy` is set; the notes it sounds, by
   channel and note, as the messages it took make them */
static int q_busy, q_sent;
static unsigned char q_on[16][128];
static unsigned long q_log[256];
static unsigned short q_bendv[16];

static unsigned short q_engine(void *c, unsigned long msg)
{
    unsigned st = (unsigned)(msg & 0xF0), ch = (unsigned)(msg & 0x0F), d1 = (unsigned)((msg >> 8) & 0x7F);
    (void)c;
    if (q_busy) return 0xFFFF;
    if (q_sent < 256) q_log[q_sent] = msg;
    q_sent++;
    if (st == 0x90 && ((msg >> 16) & 0x7F)) q_on[ch][d1] = 1;
    else if (st == 0x80 || st == 0x90) q_on[ch][d1] = 0;
    else if (st == 0xB0 && (d1 == 120 || d1 == 123)) memset(q_on[ch], 0, sizeof(q_on[ch]));
    else if (st == 0xE0) q_bendv[ch] = (unsigned short)(d1 | (((msg >> 16) & 0x7F) << 7));
    return 0;
}

static int q_sounding(void)
{
    int c, n, k = 0;
    for (c = 0; c < 16; c++)
        for (n = 0; n < 128; n++) k += q_on[c][n];
    return k;
}

static int run_shutdown(struct life_model *m, unsigned long refuse)
{
    struct bep_life l;
    memset(m, 0, sizeof(*m));
    m->refuse = refuse;
    m->step = 10;
    l.close = m_close;
    l.detach = m_detach;
    l.ms = m_ms;
    l.c = m;
    return bep_shutdown(&l, 5000);
}

int main(void)
{
    unsigned short bend;

    /* the frequency table is in sixteenths of a hertz: 440 Hz has no bend */
    bend = 0;
    ck(bep_freq_note(440, &bend) == 69 && bend == 8192, "440 Hz: note 69, no bend");
    bend = 0;
    ck(bep_freq_note(880, &bend) == 81 && bend == 8192, "880 Hz: note 81, no bend");
    /* between two notes: the nearer one, and its bend */
    ck(bep_freq_note(452, &bend) == 69 && bend == 10117, "452 Hz: note 69, bend 10117");
    /* nearer the note above by less than a semitone */
    ck(bep_freq_note(16, &bend) == 12 && bend == 6595, "16 Hz: note 12, bend 6595");
    ck(bep_freq_note(12000, &bend) == 126 && bend == 9134, "12000 Hz: note 126, bend 9134");
    /* the last note, and the bend's two bounds */
    ck(bep_freq_note(12600, &bend) == 127 && bend == 8478, "12600 Hz: note 127, bend 8478");
    ck(bep_freq_note(20000, &bend) == 127 && bend == 12288, "20000 Hz: the bend at its top");

    /* the note's length: a quarter note at 120 is 500 ms, a dot half of it again */
    ck(bep_note_len(120, 4, 0) == 500, "a quarter note at 120");
    ck(bep_note_len(120, 8, 1) == 375, "an eighth note with one dot");
    ck(bep_note_len(120, 8, 2) == 437, "an eighth note with two dots");
    ck(bep_note_len(32, 1, 0) == 7500, "a whole note at the slowest tempo");
    ck(bep_note_len(255, 1, 0) == 941, "a whole note at the fastest tempo");
    ck(bep_note_len(120, 256, 8) == 11, "the shortest note with every dot");

    /* the sounding part: legato whole, staccato three quarters, normal seven eighths */
    ck(bep_gate(500, 1) == 500, "legato");
    ck(bep_gate(500, 2) == 375, "staccato");
    ck(bep_gate(500, 0) == 437, "normal");

    /* the note number and the velocity */
    ck(bep_note_of(0, 0) == 0, "no note");
    ck(bep_note_of(14, 0) == 37, "value 14 with no pitch is note 37");
    ck(bep_note_of(84, 83) == 190, "the highest note and pitch");
    ck(bep_velocity(0) == 1, "no volume still sounds");
    ck(bep_velocity(1) == 1, "one volume is one");
    ck(bep_velocity(128) == 64, "half the volume");
    ck(bep_velocity(255) == 127, "the highest volume");

    /* the noise sources: the periods from 42 up, the whites from 38 */
    ck(bep_noise_note(0) == 42, "the first period");
    ck(bep_noise_note(3) == 48, "the last period");
    ck(bep_noise_note(4) == 38, "the first white");
    ck(bep_noise_note(7) == 41, "the last white");

    /* the sound's length: 55 ms a tick, 55 s at most */
    ck(bep_sound_ms(0) == 0, "no length");
    ck(bep_sound_ms(100) == 5500, "100 ticks");
    ck(bep_sound_ms(1000) == 55000, "1000 ticks");
    ck(bep_sound_ms(2000) == 55000, "past 1000 ticks");

    /* a [sounds] value: the file name before its comma; "none" and empty play nothing */
    {
        char s[32];
        strcpy(s, "ding.wav, a bell");
        name(s, 1, "ding.wav", "a file name and its description");
        strcpy(s, "chimes.wav");
        name(s, 1, "chimes.wav", "a file name alone");
        strcpy(s, "None");
        name(s, 0, "None", "none in any case");
        strcpy(s, "none");
        name(s, 0, "none", "none");
        strcpy(s, "");
        name(s, 0, "", "empty");
        strcpy(s, ", a bell");
        name(s, 0, "", "a description alone");
        strcpy(s, "no");
        name(s, 1, "no", "a word that only starts like none");
        strcpy(s, "nonex.wav");
        name(s, 1, "nonex.wav", "a file name that only starts like none");
    }

    /* a WAV file's format: PCM, 8 or 16 bits, one or two channels, its block
       alignment one frame of channels * (bits / 8) */
    ck(bep_wav_ok(1, 4, 16, 2) == 1, "16-bit stereo PCM");
    ck(bep_wav_ok(1, 2, 16, 1) == 1, "16-bit mono PCM");
    ck(bep_wav_ok(1, 2, 8, 2) == 1, "8-bit stereo PCM");
    ck(bep_wav_ok(1, 1, 8, 1) == 1, "8-bit mono PCM");
    ck(bep_wav_ok(0, 4, 16, 2) == 0, "not PCM");
    ck(bep_wav_ok(1, 0, 16, 2) == 0, "no block");
    ck(bep_wav_ok(1, 4, 24, 2) == 0, "24 bits");
    ck(bep_wav_ok(1, 4, 16, 0) == 0, "no channel");
    ck(bep_wav_ok(1, 4, 16, 3) == 0, "three channels");
    /* the alignment is the frame, not anything the file says: an alignment larger
       than the ring would leave wav_fill always short of a whole block */
    ck(bep_wav_ok(1, 32768, 8, 1) == 0, "an alignment larger than the ring");
    ck(bep_wav_ok(1, 2, 8, 1) == 0, "8-bit mono with a two-byte block");
    ck(bep_wav_ok(1, 1, 16, 1) == 0, "16-bit mono with a one-byte block");
    ck(bep_wav_ok(1, 4, 8, 1) == 0, "8-bit mono with a four-byte block");
    ck(bep_wav_ok(1, 8, 16, 2) == 0, "16-bit stereo with an eight-byte block");

    /* a WAV file's length: the most the driver holds, a whole block */
    ck(bep_wav_len(1000, 4, 524288) == 1000, "a whole length");
    ck(bep_wav_len(1002, 4, 524288) == 1000, "a part block dropped");
    ck(bep_wav_len(0, 4, 524288) == 0, "no length");
    ck(bep_wav_len(524287, 4, 524288) == 524284, "the last part block dropped");
    ck(bep_wav_len(524289, 4, 524288) == 524288, "the most the driver holds");
    /* a sound is over once everything sent has been played, or at once where its device
       is gone, part sent or all of it, the counters standing where they stopped */
    ck(!bep_wav_over(1000, 4000, 1000, 1000, 0), "part sent, played so far: not over");
    ck(!bep_wav_over(4000, 4000, 3000, 4000, 0), "all sent, not all played: not over");
    ck(bep_wav_over(4000, 4000, 4000, 4000, 0), "all sent and played: over");
    ck(bep_wav_over(4000, 4000, 0xFFFFFFF0UL + 4000UL, 0xFFFFFFF0UL + 4000UL, 0),
       "all played, the counters wrapped: over");
    ck(!bep_wav_over(4000, 4000, 0xFFFFFFF0UL, 0xFFFFFFF0UL + 4000UL, 0),
       "not all played, the counters wrapped: not over");
    ck(bep_wav_over(1000, 4000, 500, 1000, 1), "the device gone, part sent: over");
    ck(bep_wav_over(4000, 4000, 3000, 4000, 1), "the device gone, all sent, not all played: over");

    /* a WAV chunk's padded length: its data and the pad byte, refused past the end */
    ck(bep_wav_skip(4, 4) == 4, "an even chunk that fills what is left");
    ck(bep_wav_skip(3, 4) == 4, "an odd chunk and its pad byte");
    ck(bep_wav_skip(12, 12) == 12, "a chunk at the very end");
    ck(bep_wav_skip(3, 3) == 0, "an odd chunk whose pad is past the end");
    ck(bep_wav_skip(4, 3) == 0, "a chunk past the end");
    ck(bep_wav_skip(0, 4) == 0, "an empty chunk");
    ck(bep_wav_skip(0xFFFFFFF8UL, 12) == 0, "a size that would seek backwards refused");
    ck(bep_wav_skip(0xFFFFFFFEUL, 0x7FFFFFFFUL) == 0, "a size past the file refused");

    /* the synthesizer read from RDCU_FN_AUD_DEVS's answer: the MIDI path only where a
       device that is there has it; the numbers bep_synth reads are rdcuapi.h's */
    ck(RDCU_AUDDEV_BYTES == 64 && RDCU_AUDDEV_CAPS == 2 && RDCU_AUDDEV_GONE == 14 && RDCU_AC_SYNTH == 0x08 &&
       (sizeof(unsigned long) != 4 || sizeof(struct rdcu_auddev) == RDCU_AUDDEV_BYTES),
       "the device entry's layout as rdcuapi.h has it (its size where a long is 32 bits, as in the driver)");
    {
        static const unsigned char syn[3] = { RDCU_AC_OUT, RDCU_AC_OUT | RDCU_AC_SYNTH, RDCU_AC_MIDI };
        static const unsigned char none[3] = { 0, 0, 0 };
        static const unsigned char gone2[3] = { 0, 1, 0 };
        unsigned long n;
        n = dev_list(3, syn, none);
        ck(bep_synth(RDCU_E_OK, devs, n) == 1, "a synthesizer on the second device: MIDI");
        ck(bep_synth(RDCU_E_BADFN, devs, n) == 0, "RDCU_E_BADFN (a DOS driver with no sound calls): the speaker");
        ck(bep_synth(RDCU_E_NODEV, devs, n) == 0, "RDCU_E_NODEV: the speaker");
        ck(bep_synth(0xFFFF, devs, n) == 0, "the busy refusal: the speaker");
        ck(bep_synth(RDCU_E_OK, devs, 0) == 0, "an empty device list: the speaker");
        ck(bep_synth(RDCU_E_OK, devs, RDCU_AUDDEV_BYTES * 2 - 1) == 0,
           "the synthesizer's entry not whole in the list: the speaker");
        n = dev_list(3, syn, gone2);
        ck(bep_synth(RDCU_E_OK, devs, n) == 0, "the synthesizer's device gone: the speaker");
        n = dev_list(1, syn + 2, none);
        ck(bep_synth(RDCU_E_OK, devs, n) == 0, "a USB MIDI device with no synthesizer: the speaker");
        n = dev_list(1, syn, none);
        ck(bep_synth(RDCU_E_OK, devs, n) == 0, "an output device with no synthesizer: the speaker");
    }

    /* Disable: the ring freed only after the engine took the close; refused past the
       deadline, the ring detached by its header once, the close asked again, the ring kept */
    {
        struct life_model m;
        ck(run_shutdown(&m, 0) == BEP_CLOSED && m.closes == 1 && m.detaches == 0, "a close taken at once: closed");
        ck(run_shutdown(&m, 3) == BEP_CLOSED && m.closes == 4 && m.detaches == 0,
           "a close refused three times, then taken: closed, never detached");
        ck(run_shutdown(&m, 499) == BEP_CLOSED && m.detaches == 0, "a close taken just before the deadline: closed");
        ck(run_shutdown(&m, 600) == BEP_CLOSED && m.detaches == 1 && m.detach_at >= 5000,
           "a close refused past the deadline, taken after the detach: detached once, then closed");
        ck(run_shutdown(&m, 0xFFFFFFFFUL) == BEP_DETACHED && m.detaches == 1 && m.detach_at >= 5000 && m.now >= 10000 &&
           m.now < 10100, "a close refused for good: detached once after 5 s, kept after 5 s more");
    }

    /* a WAV stream's start: asked again while busy, its answer taken; a refusal that is
       not busy, or busy past the deadline, is not a start */
    {
        struct ask_model m;
        ck(run_ask(&m, 0, RDCU_E_OK) == RDCU_E_OK && m.calls == 1, "a start taken at once");
        ck(run_ask(&m, 5, RDCU_E_OK) == RDCU_E_OK && m.calls == 6, "a start refused as busy five times, then taken");
        ck(run_ask(&m, 0, RDCU_E_NODEV) == RDCU_E_NODEV && m.calls == 1, "a start refused (NODEV): answered at once");
        ck(run_ask(&m, 0xFFFFFFFFUL, RDCU_E_OK) == 0xFFFF && m.now >= 1000 && m.now < 1100,
           "a start busy for good: busy after the deadline");
    }

    /* Disable silences every channel the driver sounds on: All Sound Off and All Notes Off
       on the four voices, the percussion channel and MessageBeep's, each asked again while
       busy, all within the deadline */
    {
        static const unsigned long want[12] = {
            0x78B0UL, 0x7BB0UL, 0x78B1UL, 0x7BB1UL, 0x78B2UL, 0x7BB2UL,
            0x78B3UL, 0x7BB3UL, 0x78B9UL, 0x7BB9UL, 0x78BEUL, 0x7BBEUL };
        struct ask_model m;
        int i, ok;
        ck(run_silence(&m, 0, RDCU_E_OK) == BEP_SILENCE && m.nsent == 12, "every channel silenced");
        for (i = 0, ok = 1; i < 12; i++)
            if (m.sent[i] != want[i]) ok = 0;
        ck(ok, "All Sound Off and All Notes Off on channels 1 to 4, 10 and 15");
        ck(run_silence(&m, 7, RDCU_E_OK) == BEP_SILENCE && m.nsent == 12, "busy refusals asked again: every channel silenced");
        ck(run_silence(&m, 0, RDCU_E_BADFN) == BEP_SILENCE && m.calls == 12,
           "a DOS driver with no sound calls: each message answered at once, none asked again");
        ck(run_silence(&m, 0xFFFFFFFFUL, RDCU_E_OK) == 0 && m.now < 1100, "busy for good: given up at the deadline");
    }

    /* the MIDI out queue: in order while the engine takes it; filled while the engine is
       busy, notes started and ended past its room, then taken again: the silence owed is
       sent first, nothing queued before the overflow after it, and no note left sounding */
    {
        static struct bep_q q;
        int i, ok;
        memset(&q, 0, sizeof(q));
        memset(q_on, 0, sizeof(q_on));
        q_busy = q_sent = 0;
        bep_q_put(&q, 0x403C90UL);
        bep_q_put(&q, 0x403C80UL);
        ck(bep_q_flush(&q, q_engine, 0) == 1 && q_sent == 2 && q_log[0] == 0x403C90UL && q_log[1] == 0x403C80UL &&
           !q_sounding(), "a note on and off, sent in order");
        q_busy = 1;
        q_sent = 0;
        bep_q_put(&q, 0x403D90UL);
        bep_q_put(&q, 0x403D80UL);
        ck(bep_q_flush(&q, q_engine, 0) == 0, "busy: the queue kept");
        q_busy = 0;
        ck(bep_q_flush(&q, q_engine, 0) == 1 && q_sent == 2 && q_log[1] == 0x403D80UL && !q_sounding(),
           "taken again: both sent, nothing sounding");
        q_busy = 1;
        q_sent = 0;
        bep_q_put(&q, 0x403C90UL);             /* a note on, its off lost in the overflow */
        for (i = 0; i < 200; i++) {
            bep_q_put(&q, 0x400090UL | ((unsigned long)(40 + i % 40) << 8) | (unsigned long)(i % 4));
            bep_q_put(&q, 0x400080UL | ((unsigned long)(40 + i % 40) << 8) | (unsigned long)(i % 4));
        }
        ck(bep_q_flush(&q, q_engine, 0) == 0 && q_sent == 0, "busy: nothing sent, the queue kept");
        q_busy = 0;
        ck(bep_q_flush(&q, q_engine, 0) == 1, "taken again: the queue emptied");
        for (i = 0, ok = q_sent > BEP_SILENCE; i < BEP_SILENCE && ok; i++)
            if ((q_log[i] & 0xF0) != 0xB0) ok = 0;
        ck(ok, "the silence owed sent first");
        ck(!q_sounding(), "no note left sounding after an overflow");
        /* the overflow while the silence is still owed: owed again from its first message */
        q_busy = 1;
        for (i = 0; i < 200; i++) bep_q_put(&q, 0x403C90UL);
        q_busy = 0;
        q_sent = 0;
        memset(q_on, 1, sizeof(q_on));
        ck(bep_q_flush(&q, q_engine, 0) == 1 && q_sent > BEP_SILENCE && q_log[0] == 0x78B0UL,
           "a second overflow: the silence from its first message");
    }

    /* the voices' entries: a frequency of 452 Hz (bend 10117) ended, then a note: the note
       plays at the centre bend, and no bend outlives its entry; and the queue not idle while
       the engine is busy with them, idle once they are answered (WaitSoundState) */
    {
        static struct bep_q q;
        unsigned long m[2];
        int n, k, at_on = -1;
        memset(&q, 0, sizeof(q));
        memset(q_on, 0, sizeof(q_on));
        q_bendv[0] = 8192;
        q_busy = 1;
        q_sent = 0;
        n = bep_entry_on(m, 0, 1, 69, 64, 10117);
        for (k = 0; k < n; k++) bep_q_put(&q, m[k]);
        n = bep_entry_off(m, 0, 0);            /* its gate ended it already: no note sounding */
        for (k = 0; k < n; k++) bep_q_put(&q, m[k]);
        n = bep_entry_on(m, 0, 0, 60, 64, 0);
        for (k = 0; k < n; k++) bep_q_put(&q, m[k]);
        ck(n == 2 && (m[0] & 0xF0) == 0xE0 && (m[1] & 0xF0) == 0x90, "a note's start: the centre bend, then the note");
        ck(!bep_q_idle(&q) && bep_q_flush(&q, q_engine, 0) == 0, "busy: the voices' messages not answered, not idle");
        q_busy = 0;
        bep_q_flush(&q, q_engine, 0);
        for (k = 0; k < q_sent; k++)
            if (q_log[k] == (0x403C90UL)) at_on = k;
        ck(bep_q_idle(&q), "answered: idle");
        ck(at_on > 0 && (q_log[at_on - 1] & 0xFFFFFFUL) == 0x4000E0UL && q_bendv[0] == 8192,
           "the note after a frequency at the centre bend");
        /* StopSound's note-offs queued while the engine is busy: the voices' queues empty,
           but WaitSoundState's S_QUEUEEMPTY not done until they are answered */
        q_busy = 1;
        bep_q_put(&q, 0x403C80UL);
        bep_q_put(&q, 0x007BB0UL);
        bep_q_flush(&q, q_engine, 0);
        ck(!bep_queue_done(1, &q), "stopped, its note-offs waiting: not done");
        q_busy = 0;
        bep_q_flush(&q, q_engine, 0);
        ck(bep_queue_done(1, &q) && !bep_queue_done(0, &q), "answered: done, only with the voices' queues empty");
        n = bep_entry_off(m, 3, 0);
        ck(n == 1 && m[0] == 0x4000E3UL, "an entry's end with no note sounding: the bend back to the centre");
        n = bep_entry_off(m, 3, 72);
        ck(n == 2 && m[0] == 0x404883UL && m[1] == 0x4000E3UL, "an entry's end: the note off, then the bend");
    }

    printf("beepmodel: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
