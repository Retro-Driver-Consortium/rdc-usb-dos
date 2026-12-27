/* atsttest.c - the DOS-independent parts of RDCUATST.EXE (record 0035, step S4b). */
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#ifdef __LINUX__
#include <unistd.h>
/* The model stubs _dos_creatnew; Watcom's Linux headers omit this DOS attribute. */
#ifndef _A_NORMAL
#define _A_NORMAL 0x00
#endif
#define MKDIR(p) mkdir(p, 0777)
#else
#include <direct.h>
#define MKDIR(p) mkdir(p)
#endif
#include "rdcuatc.h"
#include "rdcuawav.h"
#include "rdcucall.h"
#include "rdcuacfg.h"

/* Also back the unwrapped 16-bit offset so that the altered copy fails by assertion. */
static unsigned char arena[RDCU_RING_BYTES + 65536UL + 4];
static unsigned model_reads, model_closes, model_releases, model_starts;
static unsigned model_api_calls, model_last_fn;
static int model_minor = 6, model_major = RDCU_API_MAJOR, model_start_status;
static unsigned model_probe_al = 0xFF, model_probe_bx = RDCU_MX_BX, model_probe_cx = RDCU_MX_CX;
static unsigned char model_pub[RDCU_PB_BYTES] = "RDCB";
union REGS {
    struct { unsigned char al, ah; } h;
    struct { unsigned short ax, bx, cx, dx, si, di; } x;
};
struct SREGS { unsigned es; };
static unsigned model_channels, model_sent, model_bad_echo, model_flushes, model_puts;
static unsigned model_notes[16];
static int model_pedal_echo, model_pedal_order;
static unsigned model_pedal_off;
static int model_echo_fail, model_echo_busy, model_reset_echo, model_busy_note_off;
static unsigned long model_busy_message;
static unsigned model_busy_attempts;
static int model_busy_message_error;
static unsigned long model_cleanup[8], model_cleanup_at, model_cleanup_tick[8];
static unsigned model_cleanup_samples, model_close_busy;
static int model_cleanup_armed, model_midi_close_status;
static unsigned model_cleanup_calls, model_cleanup_notes;
static const unsigned char pedal_down[] = { 0xB2, 64, 127 };
static const unsigned char pedal_failed[] = {
    64, 0, 0xB3, 64, 127, 121, 0, 0x94, 60, 100
};
static const unsigned char reset_first[] = { 0x92, 60, 100, 0xB5, 64, 127 };
static const unsigned char reset_next[] = { 0xFF, 0x94, 61, 100, 0xB3, 64, 127 };
static const unsigned char pedal_first[] = { 0x92, 60, 100, 0xB2, 1, 0, 64 };
static const unsigned char pedal_next[] = {
    0xF8, 64, 0xB3, 64, 127, 121, 0, 0xB4, 64, 127, 64, 63, 0xB5, 64, 127,
    0xC6, 3, 0x98, 40, 0, 0x97
};
static unsigned long model_clock, model_tick, model_drain_at, model_finish_at, model_started;
static int model_putchar_fail, model_drum;
static int model_cancel_final_drum, model_final_drum;
static unsigned long model_final_hit_at, model_drum_off_at;
static unsigned model_drum_ons, model_empty_lists;
static int model_cancel_drum, model_drum_sounding, model_devs_status, model_devs_empty;
static int model_boundary, model_running, model_cancel_play, model_resets;
static unsigned long model_rate = 44100, model_format = 0x210, model_played;
static int model_open_ok, model_underrun, model_error_status;
static unsigned model_paragraphs, model_file_closes;
static unsigned model_source_sets, model_vol_reads, model_mixer_reads, model_mix_gets;
static unsigned model_creates, model_removes, model_renames;
static int model_empty_path, model_path_error, model_backup_named, model_stage_named;
static int model_write_fail, model_close_fail, model_publish_fail, model_rollback_fail, model_backup_fail;
static FILE *model_stage;
static int model_final_close_fail, model_final_close_hit;
static int model_backup_stat_fail, model_backup_error;
static int model_remove_fail, model_pending_write, model_capture_write_fail;
static int model_rec_rename_fail, model_rec_old_path, model_rec_new_path;
static const unsigned char capture_frame[] = { 0x31, 0x82, 0xAF, 0x04 };
static int model_key, model_read_error, model_flush_error, model_stdout_error;
static int model_busy, model_restore_calls, model_restored;
static unsigned model_open_dev, model_mix_dev, model_midi_dev;
static unsigned model_expected_midi = 0xFF, model_bad_midi;
static struct rdcu_volrec model_vol;
static unsigned model_mute_gets;
static char model_mute_shown[8];
static unsigned model_irq = 1, model_loads, model_torn, model_copy, model_early;
static unsigned long model_old, model_next;
static volatile unsigned long *model_cursor;

static int model_request(void);
static const void *model_buffer;
static unsigned model_seg(const void *p);
static unsigned model_off(const void *p);
static void check(int ok, const char *what);
static void segread(struct SREGS *sr);
static void int86x(int intr, union REGS *in, union REGS *out, struct SREGS *sr);
static void *model_pointer(unsigned seg, unsigned off);
static int model_fclose(FILE *f);
static int model_cfg_close(FILE *f);
static int model_stat(const char *path, struct stat *info);
static int keyhit(void);
static volatile unsigned long *model_tick_address(void);
static unsigned long model_load(volatile unsigned long *p);
static void model_store(volatile unsigned long *p, unsigned long value);
static void *model_memcpy(void *dst, const void *src, size_t n);
static int model_flush(FILE *f);
static int model_ferror(FILE *f);
static int model_putchar(int c);
static int model_printf(const char *fmt, ...);
static int model_put_line(const char *line);
static int model_alloc(unsigned size, unsigned *seg);
static int model_free(unsigned seg);
static int model_path(char *path, unsigned size, const char *dir);
static int model_read_vols(const char *path, struct auc_vol *out, int max, int *count);
static unsigned model_create(const char *path, unsigned attr, int *handle);
static unsigned model_close(int handle);
static int model_write(const char *path, const struct auc_vol *out, int n);
static int model_rename(const char *from, const char *to);
static int model_remove(const char *path);
static size_t model_fwrite(const void *buf, size_t size, size_t n, FILE *f);

#define RDCU_ATST_MODEL
#define __far
#define MK_FP(s, o) model_pointer(s, o)
#define FP_SEG(p) model_seg(p)
#define FP_OFF(p) model_off(p)
#define _fmemcmp memcmp
#define fclose model_fclose
#define stat(path, info) model_stat(path, info)
#define _dos_creatnew model_create
#define _dos_close model_close
#define auc_read model_read_vols
#define auc_write model_write
#define rename model_rename
#define remove model_remove
#define fwrite model_fwrite
#define _dos_allocmem model_alloc
#define _dos_freemem model_free
#define _fmemset memset
#define _fmemcpy model_memcpy
#define auc_path model_path
#define fflush model_flush
#undef ferror
#define ferror model_ferror
#undef putchar
#define putchar model_putchar
#define printf model_printf
#define puts model_put_line
#define main atst_main
#include <rdcuatst.c>
#undef main
#undef puts
#undef printf
#undef putchar
#undef fflush
#undef ferror
#undef auc_path
#undef auc_write
#undef auc_read
#undef fwrite
#undef remove
#undef rename
#undef fclose
#undef stat

#define fclose model_cfg_close
#include <rdcuacfg.c>
#undef fclose

static unsigned checks, fails;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s\n", what);
    }
}

static void args(void)
{
    struct at_args a;
    char *list[] = { "RDCUATST" };
    char *help[] = { "RDCUATST", "/?" };
    char *log[] = { "RDCUATST", "loG" };
    char *tone[] = { "RDCUATST", "Tone", "880", "255", "3" };
    char *play[] = { "RDCUATST", "PLAY", "a.wav", "6" };
    char *rec[] = { "RDCUATST", "REC", "a.wav", "4", "7", "48000" };
    char *midi[] = { "RDCUATST", "MIDI", "8" };
    char *in[] = { "RDCUATST", "MIDIIN", "3", "5", "echo" };
    char *mix[] = { "RDCUATST", "MIX", "9", "INPUT", "50" };
    char *src[] = { "RDCUATST", "MIX", "4", "src", "line" };
    char *invalid[] = { "RDCUATST", "SB" };

    check(at_parse(1, list, &a) && a.cmd == AT_LIST, "no arguments list");
    check(at_parse(2, help, &a) && a.cmd == AT_HELP, "help");
    check(at_parse(2, log, &a) && a.cmd == AT_LOG, "log");
    check(at_parse(2, tone, &a) && a.cmd == AT_TONE && a.hz == 440 &&
          a.secs == 2 && a.dev == AT_DEFAULT_DEV && a.rate == 44100, "tone defaults");
    check(at_parse(5, tone, &a) && a.hz == 880 && a.dev == 255 && a.secs == 3, "tone arguments");
    tone[2] = "22049";
    check(at_parse(3, tone, &a) && a.hz == 22049, "tone just below half the rate");
    tone[2] = "22050";
    check(!at_parse(3, tone, &a), "tone at half the rate refused");
    tone[2] = "22051";
    check(!at_parse(3, tone, &a), "tone above half the rate refused");
    tone[2] = "65536";
    check(!at_parse(3, tone, &a), "tone frequency overflow");
    tone[2] = "-1";
    check(!at_parse(3, tone, &a), "negative frequency");
    tone[2] = "0";
    check(!at_parse(3, tone, &a), "zero frequency");
    tone[2] = "440x";
    check(!at_parse(3, tone, &a), "trailing characters in frequency");
    check(at_parse(4, play, &a) && a.cmd == AT_PLAY && a.dev == 6 && !strcmp(a.file, "a.wav"), "play arguments");
    check(!at_parse(2, play, &a), "play missing file");
    play[2] = "";
    check(!at_parse(4, play, &a), "empty filename");
    check(at_parse(3, rec, &a) && a.cmd == AT_REC && a.rate == 44100 &&
          a.secs == 5 && a.dev == AT_DEFAULT_DEV, "record defaults");
    check(at_parse(6, rec, &a) && a.dev == 7 && a.secs == 4 && a.rate == 48000, "record arguments");
    rec[5] = "42949672960";
    check(!at_parse(6, rec, &a), "decimal field overflow");
    rec[5] = "4295015296";
    check(!at_parse(6, rec, &a), "decimal overflow wrapping to 48000");
    rec[5] = "134217728";
    check(!at_parse(6, rec, &a), "record length overflow");
    check(at_parse(2, midi, &a) && a.cmd == AT_MIDI && a.dev == 255, "MIDI synthesizer default");
    check(at_parse(3, midi, &a) && a.dev == 8, "explicit MIDI device");
    midi[2] = "256";
    check(!at_parse(3, midi, &a), "device overflow");
    check(!at_parse(2, in, &a), "MIDI input requires a device");
    check(at_parse(3, in, &a) && a.cmd == AT_MIDIIN && a.dev == 3 && a.secs == 10 && !a.echo, "MIDI input defaults");
    check(at_parse(5, in, &a) && a.secs == 5 && a.echo, "MIDI echo");
    in[4] = "silent";
    check(!at_parse(5, in, &a), "unrecognized MIDI echo option");
    check(at_parse(3, mix, &a) && a.cmd == AT_MIX && a.dev == 9, "show mixer");
    check(!at_parse(4, mix, &a), "missing mixer value");
    check(at_parse(5, mix, &a) && a.cmd == AT_SET && a.control == RDCU_MX_INPUT &&
          a.value == 0x7FFF7FFFUL, "mixer volume scaling");
    mix[4] = "0";
    check(at_parse(5, mix, &a) && a.value == 0, "zero volume");
    mix[4] = "100";
    check(at_parse(5, mix, &a) && a.value == 0xFFFFFFFFUL, "full volume");
    mix[4] = "101";
    check(!at_parse(5, mix, &a), "volume beyond 100 percent");
    mix[3] = "treble";
    check(!at_parse(5, mix, &a), "unknown mixer control");
    check(at_parse(5, src, &a) && a.control == RDCU_MX_SRC && a.value == RDCU_AS_LINE, "mixer source");
    {
        char *mute[] = { "RDCUATST", "MIX", "4", "mute", "1" };
        check(at_parse(5, mute, &a) && a.cmd == AT_SET && a.control == RDCU_MX_MUTE && a.value == 1, "mixer mute");
        mute[4] = "0";
        check(at_parse(5, mute, &a) && a.control == RDCU_MX_MUTE && a.value == 0, "mixer unmute");
        mute[4] = "2";
        check(!at_parse(5, mute, &a), "mute other than 0 or 1");
        mute[4] = "on";
        check(!at_parse(5, mute, &a), "mute as a word");
    }
    src[4] = "headphone";
    check(!at_parse(5, src, &a), "unknown recording source");
    check(!at_parse(2, invalid, &a), "SB omitted");
    invalid[1] = "ISA";
    check(!at_parse(2, invalid, &a), "ISA omitted");
    invalid[1] = "/USB";
    check(!at_parse(2, invalid, &a), "USB switch omitted");
}

static void transfer(void)
{
    int count = -1;
    check(!at_devcount(RDCU_E_NODEV, 64, 2, &count) && count == 0, "NODEV is an empty list");
    check(!at_devcount(0, 0, 2, &count) && count == 0, "empty list reply");
    check(!at_devcount(0, 128, 2, &count) && count == 2, "device count");
    check(at_devcount(0, 65, 2, &count) == RDCU_E_IO, "partial device record");
    check(at_devcount(0, 192, 2, &count) == RDCU_E_IO, "oversized device reply");
    check(at_devcount(RDCU_E_BUSY, 0, 2, &count) == RDCU_E_BUSY, "device list busy");
    check(at_offset(32772UL) == 4, "ring offset wraps at 32 KB");
    check(at_used(3, 0xFFFFFFFEUL) == 5, "32-bit cursor rollover");
    check(at_used(32768UL, 0) == 32768U, "full ring");
    check(at_used(32769UL, 0) == 32768U, "cursor distance bounded to ring");
    check(at_chunk(36, 128, 128, 4) == 36, "last block limited by duration");
    check(at_chunk(128, 31, 64, 4) == 28, "only available whole frames");
    check(at_chunk(65536UL, 128, 32, 4) == 32, "bounded buffer and 32-bit length");
    check(at_chunk(128, 3, 64, 4) == 0, "partial frame cannot transfer");
    check(at_chunk(5, 5, 5, 1) == 5, "single-byte frames");
}

static void segread(struct SREGS *sr)
{
    sr->es = 0;
}

static void int86x(int intr, union REGS *in, union REGS *out, struct SREGS *sr)
{
    if (in->h.al || in->x.bx) {
        int valid = intr == 0x2F && in->h.ah == RDCU_MX_FIRST + 1 && in->h.al == 1 &&
                    sr->es == 0x2000 && in->x.bx == 0x30;
        if (!valid) check(0, "request uses INT 2Fh, installed AH, AL=01h and the request ES:BX");
        out->x.ax = valid ? (unsigned short)model_request() : RDCU_E_BADARG;
        return;
    }
    if (intr != 0x2F || in->h.ah != RDCU_MX_FIRST + 1 ||
        in->x.bx || in->x.cx || model_minor < 0) return;
    out->h.al = (unsigned char)model_probe_al;
    out->x.bx = (unsigned short)model_probe_bx;
    out->x.cx = (unsigned short)model_probe_cx;
    out->x.di = 0x80;
    sr->es = 0x1000;
    model_pub[RDCU_PB_VERSION] = (unsigned char)model_minor;
    model_pub[RDCU_PB_VERSION + 1] = (unsigned char)model_major;
}

/* Give the request and its data distinct real-mode addresses on the flat host. */
static unsigned model_seg(const void *p)
{
    return p == &req ? 0x2000 : p == arena ? 1 : 0x3000;
}

static unsigned model_off(const void *p)
{
    if (p == &req) return 0x30;
    if (p == arena) return 0;
    model_buffer = p;
    return 0x40;
}

static void *model_pointer(unsigned seg, unsigned off)
{
    if (seg == 0x3000 && off == 0x40) return (void *)model_buffer;
    if (seg == 0x40 && off == 0x6C) return (void *)model_tick_address();
    if (seg == 0x1000 && off == 0x80) return model_pub;
    if (seg == 1 && !off) return arena;
    return NULL;
}

static int model_fclose(FILE *f)
{
    model_file_closes++;
    return fclose(f);
}

static int model_cfg_close(FILE *f)
{
    int st = fclose(f);
    if (model_final_close_fail == 2) {
        model_final_close_hit++;
        return EOF;
    }
    return st;
}

static int model_stat(const char *path, struct stat *info)
{
    if (model_backup_stat_fail && !strcmp(path, "RDCUAUD.BAK")) {
        errno = EACCES;
        return -1;
    }
    return stat(path, info);
}

static volatile unsigned long *model_tick_address(void)
{
    if (model_cleanup_armed) {
        /* Start with cleanup's first clock read. Let a whole control round
           fit in one tick so a missing wait can retry at the same tick. */
        if (!model_cleanup_samples) model_cleanup_at = model_clock;
        if (model_cleanup_samples && model_cleanup_samples % 32 == 0) model_clock++;
        model_cleanup_samples++;
        model_tick = model_clock;
    } else model_tick = model_clock++;
    if (model_boundary && model_running && model_tick == model_started + 55) {
        /* The engine publishes one frame as DOS samples the deadline tick. */
        if (model_open_dev == 11) {
            memcpy(rdata(), capture_frame, sizeof(capture_frame));
            ring->wr += sizeof(capture_frame);
        } else ring->pos = ring->rd += 4;
    }
    if (model_boundary && model_open_dev == 13 && ring->wr > AT_RINGDATA)
        ring->pos = ring->wr;
    if (model_drain_at && model_tick == model_drain_at) ring->pos += 4;
    if (model_finish_at && model_tick == model_finish_at) ring->pos = ring->wr;
    return &model_tick;
}

static void tick_wait(void *ctx)
{
    (void)ctx;
    if (model_echo_busy) model_clock++;
}

static int keyhit(void)
{
    if (model_cancel_final_drum && model_final_drum && model_clock - model_final_hit_at >= 2)
        return 1;
    if (model_running && (model_cancel_play == 1 ||
        (model_cancel_play == 2 && ring->wr == 8))) {
        ring->pos = ring->rd = 4;
        ring->flags |= RDCU_RF_UNDERRUN;
        return 1;
    }
    if (model_key && model_reads >= (model_echo_busy ? 1U : 2U)) {
        if (model_echo_busy) model_cleanup_armed = 1;
        return 1;
    }
    return model_cancel_drum && model_drum_ons;
}

static int model_alloc(unsigned size, unsigned *seg)
{
    model_paragraphs = size;
    /* The tool owns initialization of the header DOS allocates. */
    memset(arena, 0xA5, RDCU_RING_BYTES);
    *seg = 1;
    return 0;
}

static int model_free(unsigned seg)
{
    (void)seg;
    model_releases++;
    return 0;
}

static int model_path(char *path, unsigned size, const char *dir)
{
    const char fixture[] = AUC_NAME;
    if (strcmp(dir, "atstmix\\") || size < sizeof(fixture)) return AUC_EPATH;
    memcpy(path, fixture, sizeof(fixture));
    return 0;
}

static int model_flush(FILE *f)
{
    if (f != stdout) {
        /* A header seek can move past an error the caller never checked. */
        if (model_pending_write && ftell(f) == AUW_HEADER + sizeof(capture_frame)) {
            model_pending_write = 0;
            return EOF;
        }
        return fflush(f);
    }
    model_flushes++;
    return model_flush_error ? EOF : 0;
}

static int model_ferror(FILE *f)
{
    return f == stdout ? model_stdout_error : ferror(f);
}

static int model_putchar(int c)
{
    model_puts++;
    return model_putchar_fail && c == 'o' ? EOF : c;
}

static int model_printf(const char *fmt, ...)
{
    int result;
    va_list args, result_args;
    va_start(args, fmt);
    if (!strcmp(fmt, "played %lu bytes%s\n")) {
        va_start(result_args, fmt);
        model_played = va_arg(result_args, unsigned long);
        model_underrun = !strcmp(va_arg(result_args, char *), " (underruns)");
        va_end(result_args);
    }
    if (!strcmp(fmt, "RDCUATST: previous recording kept in %s\n"))
        model_rec_old_path = !strcmp(va_arg(args, const char *), "RDCU0000.BAK");
    if (!strcmp(fmt, "RDCUATST: previous settings kept in %s\n"))
        model_backup_named = !strcmp(va_arg(args, const char *), "RDCUAUD.BAK");
    if (!strcmp(fmt, "  mute    %s\n")) {
        strncpy(model_mute_shown, va_arg(args, const char *), sizeof(model_mute_shown) - 1);
        model_mute_shown[sizeof(model_mute_shown) - 1] = 0;
    }
    if (!strcmp(fmt, "RDCUATST: new recording kept in %s\n"))
        model_rec_new_path = !strcmp(va_arg(args, const char *), "RDCU0000.TMP");
    va_end(args);
    va_start(args, fmt);
    if (!strcmp(fmt, "RDCUATST: %s: %s (%d)\n")) {
        const char *where;
        va_start(result_args, fmt);
        where = va_arg(result_args, const char *);
        model_path_error = !strcmp(where, "mixer settings path");
        model_stage_named = !strcmp(where, "RDCUAUD.TMP");
        model_backup_error = !strcmp(where, "RDCUAUD.BAK");
        (void)va_arg(result_args, const char *);
        model_error_status = va_arg(result_args, int);
        va_end(result_args);
    }
    result = vprintf(fmt, args);
    va_end(args);
    return result;
}

static int model_put_line(const char *line)
{
    if (!strcmp(line, "No USB sound device is present.")) model_empty_lists++;
    return puts(line);
}

static unsigned model_create(const char *path, unsigned attr, int *handle)
{
    struct stat info;
    (void)attr;
    model_creates++;
    if (!stat(path, &info) || errno != ENOENT) return 1;
    model_stage = fopen(path, "wb");
    *handle = 1;
    return model_stage ? 0 : 1;
}

static unsigned model_close(int handle)
{
    int failed = model_close_fail;
    (void)handle;
    model_close_fail = 0;
    return fclose(model_stage) != 0 || failed;
}

static int model_read_vols(const char *path, struct auc_vol *out, int max, int *count)
{
    model_mixer_reads++;
    return auc_read(path, out, max, count);
}

static int model_write(const char *path, const struct auc_vol *out, int n)
{
    if (model_write_fail == 1) {
        FILE *f = fopen(path, "wb");
        if (f) {
            fputc('R', f);
            fclose(f);
        }
        return AUC_EIO;
    }
    model_final_close_fail = model_final_close_fail == 1 && !strcmp(path, "RDCUAUD.TMP") ? 2 : 0;
    n = auc_write(path, out, n);
    model_final_close_fail = 0;
    return n;
}

static int model_rename(const char *from, const char *to)
{
    model_renames++;
    if ((model_rec_rename_fail == 1 && !strcmp(to, "RDCU0000.BAK")) ||
        (model_rec_rename_fail >= 2 && !strcmp(from, "RDCU0000.TMP")) ||
        (model_rec_rename_fail == 3 && !strcmp(from, "RDCU0000.BAK"))) return -1;
    if ((model_publish_fail && !strcmp(from, "RDCUAUD.TMP")) ||
        (model_rollback_fail && !strcmp(from, "RDCUAUD.BAK")) ||
        (model_backup_fail && !strcmp(to, "RDCUAUD.BAK"))) return -1;
    return rename(from, to);
}

static int model_remove(const char *path)
{
    model_removes++;
    if (model_remove_fail && !strcmp(path, "RDCUAUD.BAK")) return -1;
    return remove(path);
}

static size_t model_fwrite(const void *buf, size_t size, size_t n, FILE *f)
{
    if (size == 1 && n == sizeof(capture_frame)) {
        if (model_capture_write_fail == 1) model_pending_write = 1;
        if (model_capture_write_fail == 2) return n;
    }
    return fwrite(buf, size, n, f);
}

static int model_request(void)
{
    unsigned long a0 = req.arg0, a1 = req.arg1, a2 = req.arg2;
    void *buf = req.buf ? model_pointer((unsigned)(req.buf >> 16), (unsigned short)req.buf) : NULL;
    unsigned len = (unsigned)req.buflen;
    if (req.status || req.retlen || req.rsv || (req.buf && !buf) || (len && !buf)) {
        check(0, "request has cleared reply fields and the packed buffer address");
        return RDCU_E_BADARG;
    }
    model_api_calls++;
    model_last_fn = req.fn;
    switch (req.fn) {
    case RDCU_FN_AUD_OPEN: {
        const struct rdcu_ring *hdr = buf;
        model_open_dev = (unsigned)(a0 & 0xFF);
        model_open_ok = (a0 == 13 || a0 == (0x100 | 11)) &&
                        a1 == model_rate && a2 == model_format &&
                        buf == arena && len == AT_RINGDATA + RDCU_RING_BYTES && model_paragraphs * 16UL >= RDCU_RING_BYTES + AT_RINGDATA &&
                        hdr->magic == RDCU_RING_MAGIC && hdr->size == AT_RINGDATA &&
                        !hdr->wr && !hdr->rd && !hdr->pos && !hdr->flags &&
                        !hdr->rsv[0] && !hdr->rsv[1];
        if (!model_open_ok) return RDCU_E_BADARG;
        req.retlen = 1;
        return 0;
    }
    case RDCU_FN_AUD_CTL:
        if (a1 == RDCU_AC_START) {
            model_starts++;
            if (model_start_status) return model_start_status;
            model_started = model_clock;
            model_running = 1;
        }
        if (a1 == RDCU_AC_RESET) {
            model_resets++;
            ring->pos = ring->rd = ring->wr;
            ring->flags &= ~(RDCU_RF_UNDERRUN | RDCU_RF_OVERRUN);
        }
        if (a1 == RDCU_AC_CLOSE) {
            if (++model_closes <= RC_TRIES + 1 && model_busy) return RDCU_E_BUSY;
            model_running = 0;
        }
        return 0;
    case RDCU_FN_AUD_MIDIIN:
        if (a1 == 2) {
            model_closes++;
            if (model_echo_busy && model_closes <= model_close_busy) {
                /* Exercise a first close that crosses into the next tick. */
                if (model_close_busy == 1) model_clock++;
                return RDCU_E_BUSY;
            }
            return model_midi_close_status;
        }
        if (a1 != 0) return 0;
        model_reads++;
        if (model_echo_fail) {
            const unsigned char *bytes = model_reads == 1 ? pedal_down : pedal_failed;
            req.retlen = model_reads == 1 ? sizeof(pedal_down) : sizeof(pedal_failed);
            memcpy(buf, bytes, (unsigned)req.retlen);
            return 0;
        }
        if (model_echo_busy) {
            unsigned ch, note, n = 0;
            unsigned char *bytes = buf;
            if (model_reads != 1) {
                model_cleanup_armed = 1;
                return RDCU_E_IO;
            }
            for (ch = 2; ch <= 4; ch++) {
                bytes[n++] = (unsigned char)(0xB0 + ch);
                bytes[n++] = 64;
                bytes[n++] = 127;
                bytes[n++] = (unsigned char)(0x90 + ch);
                for (note = 40; note < 70; note++) {
                    bytes[n++] = (unsigned char)note;
                    bytes[n++] = 100;
                }
            }
            req.retlen = n;
            return 0;
        }
        if (model_pedal_echo || model_reset_echo) {
            if (model_reads == 1) {
                req.retlen = model_reset_echo ? sizeof(reset_first) : sizeof(pedal_first);
                memcpy(buf, model_reset_echo ? reset_first : pedal_first, (unsigned)req.retlen);
            } else if (model_reads == 2) {
                req.retlen = model_reset_echo ? sizeof(reset_next) : sizeof(pedal_next);
                memcpy(buf, model_reset_echo ? reset_next : pedal_next, (unsigned)req.retlen);
            } else return model_read_error;
            return 0;
        }
        if (model_reads == 1) {
            memcpy(buf, model_drum ? "\x99\x24" : "\x92\x3C", 2);
            req.retlen = 2;
        } else if (model_reads == 2) {
            memcpy(buf, "\xF8\x64\x3D\x64", 4);
            req.retlen = model_drum ? 2 : 4;
        } else if (model_read_error) {
            return RDCU_E_IO;
        }
        return 0;
    case RDCU_FN_AUD_MIDI:
        model_midi_dev = (unsigned)a0;
        if (a0 != model_expected_midi) model_bad_midi++;
        if (model_echo_busy || (model_reset_echo && !buf)) {
            if (buf) return 0;
            if (model_cleanup_calls < sizeof(model_cleanup) / sizeof(model_cleanup[0])) {
                model_cleanup[model_cleanup_calls] = a1;
                model_cleanup_tick[model_cleanup_calls] = model_clock;
            }
            model_cleanup_calls++;
            if ((a1 & 0xF0) == 0x80) model_cleanup_notes++;
            return model_echo_busy && (!model_busy_note_off || (a1 & 0xF0) == 0x80) ? RDCU_E_BUSY : 0;
        }
        if (!buf && model_busy_message && a1 == model_busy_message) {
            if (++model_busy_attempts == 1) return RDCU_E_BUSY;
            if (model_busy_message_error) return model_busy_message_error;
        }
        if (buf && model_echo_fail) return ++model_sent == 2 ? RDCU_E_IO : 0;
        if (buf) {
            static const unsigned char notes[] = { 0x92, 0x3C };
            static const unsigned char drum[] = { 0x99, 0x24 };
            static const unsigned char continuation[] = { 0xF8, 0x64, 0x3D, 0x64 };
            const unsigned char *expected = model_sent ? continuation : model_drum ? drum : notes;
            unsigned count = model_sent && !model_drum ? sizeof(continuation) : sizeof(notes);
            if (model_reset_echo) {
                expected = model_sent ? reset_next : reset_first;
                count = model_sent ? sizeof(reset_next) : sizeof(reset_first);
            } else if (model_pedal_echo) {
                expected = model_sent ? pedal_next : pedal_first;
                count = model_sent ? sizeof(pedal_next) : sizeof(pedal_first);
            }
            if (model_sent >= 2 || len != count || memcmp(buf, expected, count))
                model_bad_echo++;
            model_sent++;
        } else if ((a1 & 0xFFFFF0UL) == 0x0040B0UL) {
            model_pedal_off |= 1U << (a1 & 15);
        } else if ((a1 & 0xFF) == 0x99) {
            model_drum_ons++;
            model_drum_sounding = 1;
            if (a1 == 0x782499UL) {
                model_final_drum = 1;
                model_final_hit_at = model_clock;
            }
        } else if ((a1 & 0xFFFFF0UL) == 0x0078B0UL) {
            model_channels |= 1U << (a1 & 15);
            if ((a1 & 15) == 9) {
                model_drum_sounding = 0;
                model_drum_off_at = model_clock;
            }
        }
        else if ((a1 & 0xFFFFF0UL) == 0x003C80UL) {
            model_notes[a1 & 15] |= 1;
            if (model_pedal_echo)
                model_pedal_order = model_pedal_off == ((1U << 2) | (1U << 5)) &&
                                    (!model_busy_message || model_busy_attempts == 2);
        }
        else if ((a1 & 0xFFFFF0UL) == 0x003D80UL) model_notes[a1 & 15] |= 2;
        else if ((a1 & 0xFFFFF0UL) == 0x002480UL) model_notes[a1 & 15] |= 4;
        return 0;
    case RDCU_FN_LOG:
        memcpy(buf, "log\r\n", 5);
        req.retlen = 5;
        return 0;
    case RDCU_FN_AUD_DEVS: {
        struct rdcu_auddev *devices = buf;
        if (model_devs_status || model_devs_empty) return model_devs_status;
        memset(devices, 0, 3 * sizeof(*devices));
        devices[0].id = 7;
        devices[0].gone = 1;
        devices[0].caps = RDCU_AC_IN | RDCU_AC_OUT;
        devices[1].id = 11;
        devices[1].caps = RDCU_AC_IN;
        devices[2].id = 13;
        devices[2].caps = RDCU_AC_OUT;
        req.retlen = 3 * RDCU_AUDDEV_BYTES;
        return 0;
    }
    case RDCU_FN_AUD_VOLS:
        if (a0 == RDCU_VOLS_PATH) {
            const char *path = model_empty_path ? "" : "atstmix\\RDCUSND.VOL";
            strcpy(buf, path);
            req.retlen = strlen(path) + 1;
            return 0;
        }
        if (a0 == RDCU_VOLS_GET) {
            model_vol_reads++;
            memcpy(buf, &model_vol, sizeof(model_vol));
            req.retlen = sizeof(model_vol);
            return 0;
        }
        if (a0 == RDCU_VOLS_SET && len == sizeof(model_vol)) {
            memcpy(&model_vol, buf, sizeof(model_vol));
            model_restore_calls++;
            model_restored = model_vol.key == 42 && model_vol.vol[0] == 0x7FFF7FFFUL &&
                             model_vol.insrc == RDCU_AS_LINE && model_vol.mute == 1;
            return 0;
        }
        break;
    case RDCU_FN_AUD_MIX:
        model_mix_dev = (unsigned)a0;
        if (a1 == (RDCU_AUD_SET | RDCU_MX_MASTER)) model_vol.vol[0] = a2;
        if (a1 == RDCU_MX_MASTER) {
            model_mix_gets++;
            req.retlen = model_vol.vol[0];
        }
        if (a1 == (RDCU_AUD_SET | RDCU_MX_MUTE)) model_vol.mute = (unsigned char)a2;
        if (a1 == RDCU_MX_MUTE) {
            model_mute_gets++;
            req.retlen = model_vol.mute;
        }
        if (a1 == (RDCU_AUD_SET | RDCU_MX_SRC)) {
            model_source_sets++;
            if (a2 == RDCU_AS_LINE || a2 == RDCU_AS_MIC) model_vol.insrc = (unsigned char)a2;
            req.retlen = model_vol.insrc;
        }
        return 0;
    }
    return RDCU_E_BADFN;
}

static unsigned irqsave(void)
{
    unsigned flags = model_irq;
    model_irq = 0;
    return flags;
}

static void irqrestore(unsigned flags)
{
    model_irq = flags;
}

static unsigned long model_load(volatile unsigned long *p)
{
    unsigned long low = *p & 0xFFFF;
    if (p == model_cursor && model_irq && ++model_loads == 1) *p = model_next;
    return (*p & 0xFFFF0000UL) | low;
}

static void model_store(volatile unsigned long *p, unsigned long value)
{
    *p = (*p & 0xFFFF0000UL) | (value & 0xFFFF);
    if (p == model_cursor && model_irq && *p != model_old && *p != model_next)
        model_torn++;
    *p = value;
}

static void *model_memcpy(void *dst, const void *src, size_t n)
{
    /* An engine service at either wrapped copy still needs the old cursor. */
    if (model_cursor) {
        if (*model_cursor != model_old) {
            model_early++;
            if (model_cursor == &ring->rd) memset((void *)src, 0xFF, n);
        }
        model_copy++;
    }
    return memcpy(dst, src, n);
}

static void interruptions(void)
{
    static const unsigned char samples[] = { 11, 22, 33, 44 };
    unsigned char got[sizeof(samples)];
    ring = (volatile struct rdcu_ring *)arena;
    model_old = 0xFFFEUL;
    model_next = 0x10002UL;
    model_cursor = &ring->wr;
    ring->wr = model_old;
    check(whole(&ring->wr) == model_next && model_loads == 4, "torn cursor read retried");
    ring->wr = model_old;
    put(samples, sizeof(samples));
    check(model_copy == 2 && !model_early && ring->wr == model_next &&
          !memcmp(rdata() + AT_RINGDATA - 2, samples, 2) &&
          !memcmp(rdata(), samples + 2, 2), "playback copies both parts before publishing");
    check(!model_torn && model_irq, "playback cursor store guarded and flags restored");
    model_cursor = &ring->rd;
    ring->rd = model_old;
    model_copy = model_early = model_torn = 0;
    get(got, ring->rd, sizeof(got));
    check(model_copy == 2 && !model_early && ring->rd == model_next &&
          !memcmp(got, samples, sizeof(got)), "recording copies both parts before releasing");
    check(!model_torn && model_irq, "recording cursor store guarded and flags restored");
    model_irq = 0;
    publish(&ring->rd, model_old);
    check(!model_irq, "publication preserves interrupts already disabled");
    model_irq = 1;
    model_cursor = NULL;
}

static void tick_rollover(void)
{
    struct rc_ticks elapsed;
    model_clock = 0xFFFFUL;
    model_cursor = &model_tick;
    model_loads = 0;
    model_next = 0x10000UL;
    rc_tick_start(&elapsed, 0xFFFFUL);
    check(rc_tick_past(&elapsed, ticks()) == 1 && model_loads == 4,
          "BIOS tick rollover advances the deadline clock by one tick");
    model_cursor = NULL;
}

static void command_results(void)
{
    unsigned long flags, pos;
    char *mix[] = { "RDCUATST", "MIX" };
    char *set[] = { "RDCUATST", "MIX", "11", "MASTER", "50" };
    char *log[] = { "RDCUATST", "LOG" };
    char *midi_args[] = { "RDCUATST", "MIDI", "13" };
    int exit_mode, rc;

    check(detect(6) == 1 && mplex == RDCU_MX_FIRST + 1,
          "the installed driver answers from a later multiplex slot");
    model_busy = 1;
    ring->magic = RDCU_RING_MAGIC;
    ring->flags = 0;
    check(!close_stream(1, 0, 0, &flags, &pos) && model_closes == RC_TRIES + 2 &&
          model_releases == 1 && !ring->magic, "busy close recovered on second close");
    model_closes = 0;
    check(close_stream(1, RDCU_E_IO, 0, &flags, &pos) == RDCU_E_IO &&
          model_closes == RC_TRIES + 2 && model_releases == 2, "close retry preserves earlier transfer error");
    model_busy = 0;

    {
        struct echo_notes notes = { 0 };
        const unsigned char first[] = { 0x92, 60 };
        const unsigned char next[] = { 0xFF, 100 };
        echo_track(&notes, first, sizeof(first), 1);
        echo_track(&notes, next, sizeof(next), 1);
        check(!notes.status && !notes.pending && !notes.channels,
              "System Reset between Note On data bytes clears running status and the partial message");
    }

    for (exit_mode = 0; exit_mode < 2; exit_mode++) {
        struct echo_notes notes = { 0 };
        const unsigned char held[] = { 0x92, 60, 100, 0xB5, 64, 127 };
        const unsigned char reset[] = { 0xFF };
        unsigned expected = exit_mode ? 0 : 1;

        echo_track(&notes, held, sizeof(held), 1);
        echo_track(&notes, reset, sizeof(reset), exit_mode);
        check(notes.channels == (expected << 2) && notes.sustain == (expected << 5) &&
              notes.started[2][60 / 8] == (expected << (60 % 8)),
              exit_mode ? "sent System Reset clears the tracked channel, pedal and note" :
                          "failed System Reset keeps the tracked channel, pedal and note");
    }

    model_reads = model_closes = model_sent = model_bad_echo = model_cleanup_calls = 0;
    model_key = model_reset_echo = 1;
    check(!midiin(3, 1, 1) && model_closes == 1 && model_sent == 2 && !model_bad_echo,
          "MIDI echo sends System Reset, Note On and pedal down in the same send");
    check(model_cleanup_calls == 3 && model_cleanup[0] == at_midi(0xB3, 64, 0) &&
          model_cleanup[1] == at_midi(0xB4, 120, 0) && model_cleanup[2] == at_midi(0x84, 61, 0),
          "MIDI echo releases exactly the pedal and note started after System Reset");
    model_key = model_reset_echo = 0;
    model_cleanup_calls = model_cleanup_notes = 0;

    for (exit_mode = 0; exit_mode < 4; exit_mode++) {
        model_reads = model_closes = model_channels = model_sent = model_bad_echo = 0;
        memset(model_notes, 0, sizeof(model_notes));
        model_drum = exit_mode == 3;
        model_key = exit_mode == 1 || model_drum;
        model_read_error = exit_mode == 2;
        rc = midiin(3, 1, 1);
        check(model_sent == 2 && !model_bad_echo, "MIDI echoes the exact bytes from both reads");
        check(rc == model_read_error && model_sent == 2 && model_closes == 1 &&
              model_channels == (1U << (model_drum ? 9 : 2)) &&
              (model_drum ? model_notes[9] == 4 : model_notes[2] == 3),
              exit_mode == 0 ? "MIDI echo releases held notes on expiry" :
              exit_mode == 1 ? "MIDI echo releases held notes on key" :
              exit_mode == 2 ? "MIDI echo releases held notes on read failure" :
                               "MIDI echo sends Note Off and All Sound Off on channel 10");
    }

    model_reads = model_closes = model_sent = model_bad_echo = model_pedal_off = model_channels = 0;
    model_key = model_pedal_echo = 1;
    check(!midiin(3, 1, 1) && model_closes == 1 && model_sent == 2 && !model_bad_echo,
          "cancel MIDI echo after a split pedal message under running status");
    check(model_pedal_off == ((1U << 2) | (1U << 5)) && model_pedal_order,
          "release only pedals still down, before cleaning up notes");
    check(model_channels == (1U << 2),
          "All Sound Off needs a complete positive-velocity Note On on its channel");
    for (exit_mode = 0; exit_mode < 2; exit_mode++) {
        model_reads = model_closes = model_sent = model_pedal_off = model_channels = 0;
        model_pedal_order = model_notes[2] = model_busy_attempts = 0;
        model_busy_message = at_midi(0xB2, exit_mode ? 120 : 64, 0);
        rc = midiin(3, 1, 1);
        check(!rc && model_closes == 1 && model_busy_attempts == 2 &&
              (exit_mode ? (model_channels & (1U << 2)) : (model_pedal_off & (1U << 2))) &&
              model_notes[2] == 1 && model_pedal_order,
              exit_mode ? "retry busy All Sound Off before Note Off and exit successfully" :
                          "retry busy pedal release before Note Off and exit successfully");
    }
    model_reads = model_closes = model_sent = model_busy_attempts = model_notes[2] = 0;
    model_busy_message = at_midi(0x82, 60, 0);
    check(midiin(3, 1, 1) == 0 && model_closes == 1 && model_busy_attempts == 2 &&
          model_notes[2] == 1, "a Note Off that succeeds on its second try leaves exit code 0");

    model_key = 0;
    model_read_error = RDCU_E_BUSY;
    model_busy_message_error = RDCU_E_IO;
    for (exit_mode = 0; exit_mode < 2; exit_mode++) {
        model_reads = model_closes = model_sent = model_busy_attempts = 0;
        model_error_status = 0;
        model_busy_message = exit_mode ? at_midi(0x82, 60, 0) : at_midi(0xB2, 64, 0);
        rc = midiin(3, 1, 1);
        check(rc == 1 && model_reads == RC_TRIES + 3 && model_closes == 1 &&
              model_busy_attempts == 2 && model_error_status == RDCU_E_IO,
              exit_mode ? "Note Off I/O error on retry takes precedence over busy input" :
                          "pedal release I/O error on retry takes precedence over busy input");
    }
    model_read_error = model_busy_message_error = 0;
    model_busy_message = 0;
    model_pedal_echo = 0;

    model_closes = model_reads = model_sent = model_pedal_off = 0;
    model_channels = model_notes[4] = 0;
    model_key = 0;
    model_echo_fail = 1;
    check(midiin(3, 1, 1) == 1 && model_sent == 2 && model_closes == 1 &&
          model_error_status == RDCU_E_IO, "MIDI echo reports a failed send after closing input");
    check(model_pedal_off == ((1U << 2) | (1U << 3)),
          "failed echo keeps the earlier pedal down and a possible new pedal down");
    check(model_channels == (1U << 4) && model_notes[4] == 1,
          "failed echo sends All Sound Off only where it may have started a note");
    model_echo_fail = 0;

    model_echo_busy = 1;
    for (exit_mode = 0; exit_mode < 3; exit_mode++) {
        model_closes = model_reads = model_cleanup_calls = model_cleanup_notes = 0;
        model_cleanup_armed = model_cleanup_samples = model_error_status = 0;
        model_key = exit_mode != 0;
        model_close_busy = exit_mode == 1;
        model_midi_close_status = exit_mode == 2 ? RDCU_E_IO : 0;
        check(midiin(3, 1, 1) == 1 && model_closes == model_close_busy + 1 &&
              model_error_status == (exit_mode == 1 ? RDCU_E_BUSY : RDCU_E_IO),
              exit_mode == 0 ? "busy MIDI cleanup preserves the first error and closes input" :
              exit_mode == 1 ? "busy output leaves time for the input close to succeed on retry" :
                               "input close I/O error takes precedence over busy output");
        check(model_clock - model_cleanup_at <= 18,
              "busy pedal releases and All Sound Off share one 18-tick limit");
        check(model_cleanup_calls > 6 && !model_cleanup_notes &&
              model_cleanup[0] == at_midi(0xB2, 64, 0) && model_cleanup[1] == at_midi(0xB3, 64, 0) &&
              model_cleanup[2] == at_midi(0xB4, 64, 0) && model_cleanup[3] == at_midi(0xB2, 120, 0) &&
              model_cleanup[4] == at_midi(0xB3, 120, 0) && model_cleanup[5] == at_midi(0xB4, 120, 0) &&
              model_cleanup[6] == at_midi(0xB2, 64, 0),
              "try every busy control once before retrying and before any Note Off");
        check(model_cleanup_calls > 6 && model_cleanup_tick[6] > model_cleanup_tick[5],
              "wait for the next tick before retrying the busy controls");
    }

    model_closes = model_reads = model_cleanup_calls = model_cleanup_notes = 0;
    model_cleanup_armed = model_cleanup_samples = model_close_busy = 0;
    model_midi_close_status = 0;
    model_busy_note_off = 1;
    check(midiin(3, 1, 1) == 1 && model_error_status == RDCU_E_BUSY &&
          model_closes == 1 && model_cleanup_notes > 1 && model_cleanup[6] == at_midi(0x82, 40, 0) && model_clock - model_cleanup_at <= 18,
          "busy Note Off retries use the same 18-tick limit as the controls");

    model_closes = model_reads = model_cleanup_calls = model_cleanup_notes = 0;
    model_cleanup_armed = model_cleanup_samples = model_busy_note_off = 0;
    model_close_busy = 0xFFFFU;
    check(midiin(3, 1, 1) == 1 && model_closes == 2 && model_clock - model_cleanup_at == 18,
          "input close retries stop at tick 18 measured from cleanup entry");
    model_echo_busy = model_key = model_cleanup_armed = 0;
    check(!atst_main(2, midi_args) && model_midi_dev == 0xFF,
          "MIDI defaults to the synthesizer at FFh");
    model_expected_midi = 13;
    model_key = 0;
    model_channels = model_drum_ons = 0;
    model_cancel_drum = 1;
    check(!atst_main(3, midi_args) && model_drum_ons == 1 && !model_drum_sounding &&
          model_channels == ((1U << 0) | (1U << 1) | (1U << 9)),
          "cancelling at the first drum Note On silences exactly the channels used");
    check(!model_bad_midi && model_midi_dev == 13, "explicit MIDI device receives every message and cleanup");
    model_expected_midi = 0xFF;
    model_cancel_drum = 0;
    model_channels = 0;
    model_final_drum = 0;
    model_cancel_final_drum = 1;
    check(!atst_main(2, midi_args) && model_final_drum && !model_drum_sounding &&
          model_channels == ((1U << 0) | (1U << 1) | (1U << 9)) &&
          model_drum_off_at - model_final_hit_at >= 2 &&
          model_drum_off_at - model_final_hit_at <= 3,
          "key during final drum wait promptly sends All Sound Off");
    model_cancel_final_drum = 0;

    model_putchar_fail = 1;
    check(atst_main(2, log) == 1 && model_puts == 2 && !model_flushes,
          "LOG command fails on the second output byte");
    model_putchar_fail = 0;
    model_flush_error = 1;
    check(showlog() == 1 && model_flushes == 1, "LOG detects failed final flush");
    model_flush_error = 0;
    model_stdout_error = 1;
    check(showlog() == 1 && model_flushes == 2, "LOG detects stream error after flush");
    model_stdout_error = 0;
    check(!showlog() && model_flushes == 3, "LOG reports success after a clean flush");

    model_vol.key = 42;
    model_vol.insrc = RDCU_AS_LINE;
    model_vol.mute = 1;
    check(!atst_main(5, set) && model_vol.vol[0] == 0x7FFF7FFFUL &&
          model_restore_calls == 0, "MIX saves its setting when no file exists yet");
    memset(&model_vol, 0, sizeof(model_vol));
    check(!atst_main(2, mix) && model_restore_calls == 1 && model_restored,
          "next MIX restores the test program settings");
    check(model_mix_dev == 11, "MIX picks the first present device");
    check(model_mute_gets == 1, "MIX reads the mute");
    {
        char *unmute[] = { "RDCUATST", "MIX", "11", "MUTE", "0" };
        struct auc_vol rec;
        int n;
        model_vol.mute = 1;
        check(!atst_main(5, unmute) && model_vol.mute == 0 && auc_read(AUC_NAME, &rec, 1, &n) == AUC_OK &&
              n == 1 && rec.mute == 0, "MIX MUTE 0 unmutes the device and saves it");
        model_mute_shown[0] = 0;
        check(!atst_main(2, mix) && !strcmp(model_mute_shown, "off"), "MIX shows an unmuted device as off");
        unmute[4] = "1";
        check(!atst_main(5, unmute) && model_vol.mute == 1 && auc_read(AUC_NAME, &rec, 1, &n) == AUC_OK &&
              n == 1 && rec.mute == 1, "MIX MUTE 1 mutes the device and saves it");
        model_mute_shown[0] = 0;
        check(!atst_main(2, mix) && !strcmp(model_mute_shown, "on"), "MIX shows a muted device as on");
    }
}

static int saved_volume(const char *path, unsigned long volume)
{
    struct auc_vol rec;
    int n;
    return auc_read(path, &rec, 1, &n) == AUC_OK && n == 1 &&
           rec.key == 42 && rec.vol[0] == volume;
}

static void mixer_failures(void)
{
    const char stage[] = "RDCUAUD.TMP", backup[] = "RDCUAUD.BAK";
    char *set[] = { "RDCUATST", "MIX", "11", "MASTER", "100" };
    struct stat info;
    char *source[] = { "RDCUATST", "MIX", "11", "SRC", "CD" };
    unsigned long old = 0x7FFF7FFFUL;
    unsigned reads = model_vol_reads, file_reads, gets;
    struct auc_vol reserved = { 99, { 0 }, 0, 0 };
    int n;

    model_empty_path = 1;
    file_reads = model_mixer_reads;
    gets = model_mix_gets;
    check(!atst_main(2, set) && model_mix_gets == gets + 1 &&
          model_mixer_reads == file_reads, "MIX shows controls without reading a file for an empty path");
    model_path_error = 0;
    check(atst_main(5, set) == 1 && model_path_error && model_vol.vol[0] == 0xFFFFFFFFUL &&
          model_mixer_reads == file_reads && saved_volume(AUC_NAME, old),
          "MIX changes the control and reports an empty path without saving");
    model_empty_path = 0;

    model_error_status = 0;
    check(atst_main(5, source) == 1 && model_error_status == RDCU_E_UNSUPPORTED &&
          model_source_sets == 1 && model_vol.insrc == RDCU_AS_LINE &&
          model_vol_reads == reads && saved_volume(AUC_NAME, old),
          "MIX reports a rejected source without saving settings");

    model_write_fail = 1;
    check(atst_main(5, set) == 1 && saved_volume(AUC_NAME, old),
          "failed partial mixer write preserves the saved records");
    model_write_fail = 0;
    model_close_fail = 1;
    check(atst_main(5, set) == 1 && saved_volume(AUC_NAME, old) &&
          stat(stage, &info) != 0 && errno == ENOENT,
          "failed staging-handle close removes the stage and preserves the saved records");
    model_close_fail = 0;
    {
        unsigned char before[AUC_HDR + AUC_REC] = { 0 }, after[sizeof(before)];
        FILE *f = fopen(AUC_NAME, "rb");
        check(f && fread(before, 1, sizeof(before), f) == sizeof(before) && fgetc(f) == EOF,
              "read all byte values of the live mixer fixture");
        if (f) fclose(f);
        model_final_close_fail = 1;
        model_final_close_hit = model_renames = 0;
        check(atst_main(5, set) == 1 && model_final_close_hit == 1 &&
              !model_renames && vol_exists(stage) == 0,
              "MIX rejects the written stage when its final fclose fails");
        f = fopen(AUC_NAME, "rb");
        check(f && fread(after, 1, sizeof(after), f) == sizeof(after) &&
              !memcmp(before, after, sizeof(before)) && fgetc(f) == EOF && !ferror(f),
              "failed final fclose preserves the live settings byte for byte");
        if (f) fclose(f);
    }
    model_backup_error = model_backup_named = 0;
    model_creates = model_renames = model_removes = 0;
    model_backup_stat_fail = 1;
    check(atst_main(5, set) == 1 && model_backup_error && model_error_status == RDCU_E_IO &&
          !model_backup_named && !model_creates && !model_renames && !model_removes &&
          saved_volume(AUC_NAME, old), "MIX reports a failed backup path check and stops");
    model_backup_stat_fail = 0;
    model_backup_error = model_backup_named = 0;
    check(!MKDIR(backup), "make a directory at the backup path");
    check(atst_main(5, set) == 1 && model_backup_error && model_error_status == RDCU_E_IO &&
          !model_backup_named && !model_creates && !model_renames && !model_removes &&
          saved_volume(AUC_NAME, old), "MIX reports a non-file backup path and stops");
    check(!rmdir(backup), "remove the backup directory fixture");
    model_backup_fail = 1;
    check(atst_main(5, set) == 1 && saved_volume(AUC_NAME, old),
          "failed backup rename preserves the saved records");
    model_backup_fail = 0;
    model_publish_fail = 1;
    check(atst_main(5, set) == 1 && saved_volume(AUC_NAME, old) && vol_exists(backup) == 0,
          "failed mixer publish puts the previous records back");
    model_rollback_fail = 1;
    check(atst_main(5, set) == 1 && vol_exists(AUC_NAME) == 0 && saved_volume(backup, old),
          "failed mixer rollback leaves the previous records in the backup");
    model_publish_fail = model_rollback_fail = 0;
    check(atst_main(5, set) == 1 && saved_volume(backup, old) && vol_exists(AUC_NAME) == 0,
          "a retry preserves a backup that still needs recovery");
    check(stat(stage, &info) != 0 && errno == ENOENT, "mixer failures remove the staged file");
    check(!auc_write(AUC_NAME, &reserved, 1), "put a different live file beside the kept backup");
    model_backup_named = 0;
    model_creates = model_removes = model_renames = 0;
    check(atst_main(5, set) == 1 && model_backup_named && !model_creates &&
          !model_removes && !model_renames && saved_volume(backup, old) &&
          !auc_read(AUC_NAME, &reserved, 1, &n) && n == 1 && reserved.key == 99,
          "a different live file does not make the rollback backup disposable");
    check(!remove(AUC_NAME) && !rename(backup, AUC_NAME), "restore mixer fixture from the kept backup");
    model_stage_named = 0;
    model_removes = model_renames = 0;
    check(!auc_write(stage, &reserved, 1) && atst_main(5, set) == 1 &&
          model_stage_named && !model_removes && !model_renames &&
          saved_volume(AUC_NAME, old) && !auc_read(stage, &reserved, 1, &n) &&
          n == 1 && reserved.key == 99, "save preserves an occupied stage");
    check(!remove(stage), "remove occupied mixer stage fixture");
    check(!atst_main(5, set) && saved_volume(AUC_NAME, 0xFFFFFFFFUL) &&
          vol_exists(backup) == 0, "successful mixer replacement publishes new records");
    set[4] = "50";
    model_remove_fail = 1;
    check(atst_main(5, set) == 1 && saved_volume(AUC_NAME, 0x7FFF7FFFUL) &&
          saved_volume(backup, 0xFFFFFFFFUL), "failed backup cleanup leaves published mixer settings");
    model_remove_fail = 0;
    set[4] = "100";
    model_backup_named = 0;
    check(atst_main(5, set) == 1 && model_backup_named &&
          saved_volume(AUC_NAME, 0x7FFF7FFFUL) && saved_volume(backup, 0xFFFFFFFFUL),
          "the next MIX save names and preserves the backup left by failed cleanup");
    check(!remove(backup), "remove kept mixer backup fixture");
    check(!remove(AUC_NAME), "remove mixer restart fixture");
}

static void list_results(void)
{
    char *list_args[] = { "RDCUATST" };
    model_devs_status = RDCU_E_NODEV;
    check(!atst_main(1, list_args) && model_empty_lists == 1, "LIST accepts NODEV as an empty list");
    model_devs_status = 0;
    model_devs_empty = 1;
    check(!atst_main(1, list_args) && model_empty_lists == 2, "LIST accepts a successful empty reply");
    model_devs_empty = 0;
}

static void command_versions(void)
{
    static const struct {
        int minor, log, sound;
    } drivers[] = {
        { -1, 0, 0 }, { 2, 0, 0 }, { 3, 1, 0 }, { 5, 1, 0 }, { 6, 1, 1 }
    };
    static struct {
        int argc;
        char *argv[5];
    } sound[] = {
        { 1, { "RDCUATST" } },
        { 2, { "RDCUATST", "TONE" } },
        { 3, { "RDCUATST", "PLAY", "unused.wav" } },
        { 3, { "RDCUATST", "REC", "unused.wav" } },
        { 2, { "RDCUATST", "MIDI" } },
        { 3, { "RDCUATST", "MIDIIN", "3" } },
        { 2, { "RDCUATST", "MIX" } },
        { 5, { "RDCUATST", "MIX", "11", "MASTER", "50" } },
    };
    char *log[] = { "RDCUATST", "LOG" };
    unsigned i, j;
    int st;
    /* An empty list proves which calls reach the driver without starting a transfer. */
    model_devs_empty = 1;
    for (i = 0; i < sizeof(drivers) / sizeof(drivers[0]); i++) {
        model_minor = drivers[i].minor;
        model_api_calls = 0;
        st = atst_main(2, log);
        check(st == !drivers[i].log && model_api_calls == (unsigned)drivers[i].log &&
              (!model_api_calls || model_last_fn == RDCU_FN_LOG),
              "LOG reaches only the 0.3 and later drivers");
        for (j = 0; j < sizeof(sound) / sizeof(sound[0]); j++) {
            model_api_calls = 0;
            st = atst_main(sound[j].argc, sound[j].argv);
            check(st == !(drivers[i].sound && j == 0) &&
                  model_api_calls == (unsigned)drivers[i].sound &&
                  (!model_api_calls || model_last_fn == RDCU_FN_AUD_DEVS),
                  "sound commands reach only the 0.6 driver");
        }
    }
    model_devs_empty = 0;

    model_pub[3] = 'X';
    check(detect(6) == 0, "installation probe rejects a foreign public-block signature");
    model_pub[3] = 'B';
    model_major = RDCU_API_MAJOR + 1;
    check(detect(6) == -1, "installation probe rejects a different major version");
    model_major = RDCU_API_MAJOR;
    model_probe_al = 0;
    check(detect(6) == 0, "installation probe requires AL=FFh");
    model_probe_al = 0xFF;
    model_probe_bx = 0;
    check(detect(6) == 0, "installation probe checks BX");
    model_probe_bx = RDCU_MX_BX;
    model_probe_cx = 0;
    check(detect(6) == 0, "installation probe checks CX");
    model_probe_cx = RDCU_MX_CX;
}

static int write_pcm_with_size(const char *path, unsigned long len, unsigned long bytes)
{
    static unsigned char samples[AT_RINGDATA + 4UL];
    unsigned char header[AUW_HEADER];
    FILE *wav = fopen(path, "wb");
    int wrote = wav && !auw_header(header, 22050, 8, 1, len) &&
                fwrite(header, 1, sizeof(header), wav) == sizeof(header) &&
                fwrite(samples, 1, bytes, wav) == bytes;
    if (wav && fclose(wav)) wrote = 0;
    return wrote;
}

static int write_pcm(const char *path, unsigned long len)
{
    return write_pcm_with_size(path, len, len);
}

static void record_failures(void)
{
    char *rec_args[] = { "RDCUATST", "REC", "atstrec.wav" };
    char *one_frame[] = { "RDCUATST", "REC", "atstrec.wav", "1", "11", "1" };
    unsigned char original[AUW_HEADER + 4], kept[sizeof(original)];
    int fault;
    FILE *wav;

    check(write_pcm(rec_args[2], 4), "write existing recording fixture");
    wav = fopen(rec_args[2], "rb");
    if (!wav || fread(original, 1, sizeof(original), wav) != sizeof(original)) {
        check(0, "read existing recording fixture");
        if (wav) fclose(wav);
        return;
    }
    fclose(wav);
    model_starts = model_closes = model_releases = 0;
    model_start_status = RDCU_E_BUSY;
    check(atst_main(3, rec_args) == 1 && model_starts == RC_TRIES + 1 && model_closes == 1 &&
          model_releases == 1 && !model_running, "REC closes the stream on a busy START");
    model_start_status = 0;
    wav = fopen(rec_args[2], "rb");
    check(wav && fread(kept, 1, sizeof(kept), wav) == sizeof(kept) &&
          !memcmp(kept, original, sizeof(kept)) && fgetc(wav) == EOF && !ferror(wav),
          "REC preserves the existing WAV on a busy START");
    if (wav) fclose(wav);
    model_starts = 0;
    model_clock = 0;
    model_error_status = 0;
    check(atst_main(3, rec_args) == 1 && model_starts == 1 &&
          model_error_status == RDCU_E_XFERTIMEOUT, "REC times out after START succeeds without frames");
    wav = fopen(rec_args[2], "rb");
    check(wav && fread(kept, 1, sizeof(kept), wav) == sizeof(kept) &&
          !memcmp(kept, original, sizeof(kept)) && fgetc(wav) == EOF && !ferror(wav),
          "REC preserves the existing WAV when START succeeds without frames");
    if (wav) fclose(wav);

    model_boundary = 1;
    model_rate = 1;
    for (fault = 1; fault <= 2; fault++) {
        model_clock = 0;
        model_error_status = 0;
        model_capture_write_fail = fault;
        check(atst_main(6, one_frame) == 1 && model_error_status == RDCU_E_IO,
              fault == 1 ? "REC reports a delayed payload write failure" :
                           "REC rejects a finalized WAV with a missing payload");
        model_pending_write = 0;
        wav = fopen(rec_args[2], "rb");
        check(wav && fread(kept, 1, sizeof(kept), wav) == sizeof(kept) &&
              !memcmp(kept, original, sizeof(kept)) && fgetc(wav) == EOF && !ferror(wav),
              "REC preserves the existing WAV after a failed write or validation");
        if (wav) fclose(wav);
    }
    model_capture_write_fail = 0;
    for (fault = 1; fault <= 2; fault++) {
        model_clock = model_renames = 0;
        model_rec_rename_fail = fault;
        check(atst_main(6, one_frame) == 1 && model_error_status == RDCU_E_IO &&
              model_renames == (fault == 1 ? 1U : 3U),
              fault == 1 ? "REC reports a failed backup rename" : "REC restores after a failed publish rename");
        wav = fopen(rec_args[2], "rb");
        check(wav && fread(kept, 1, sizeof(kept), wav) == sizeof(kept) &&
              !memcmp(kept, original, sizeof(kept)) && fgetc(wav) == EOF && !ferror(wav) &&
              vol_exists("RDCU0000.BAK") == 0 && vol_exists("RDCU0000.TMP") == 0,
              "a single REC rename failure preserves the original bytes under the original name");
        if (wav) fclose(wav);
    }
    model_clock = 0;
    model_rec_rename_fail = 3;
    check(atst_main(6, one_frame) == 1 && model_rec_old_path && model_rec_new_path &&
          vol_exists(rec_args[2]) == 0, "REC reports both recovery paths after both renames fail");
    model_rec_rename_fail = 0;
    wav = fopen("RDCU0000.BAK", "rb");
    check(wav && fread(kept, 1, sizeof(kept), wav) == sizeof(kept) &&
          !memcmp(kept, original, sizeof(kept)) && fgetc(wav) == EOF && !ferror(wav),
          "REC keeps the previous recording in the backup");
    if (wav) fclose(wav);
    wav = fopen("RDCU0000.TMP", "rb");
    check(wav && !verify_recording("RDCU0000.TMP", 1, sizeof(capture_frame)) &&
          !fseek(wav, AUW_HEADER, SEEK_SET) &&
          fread(kept, 1, sizeof(capture_frame), wav) == sizeof(capture_frame) &&
          !memcmp(kept, capture_frame, sizeof(capture_frame)),
          "REC keeps the verified new recording in the temporary file");
    if (wav) fclose(wav);
    remove("RDCU0000.BAK");
    remove("RDCU0000.TMP");
    remove(rec_args[2]);
    model_boundary = 0;
    model_rate = 44100;

    rec_args[2] = "missing/atstrec.wav";
    model_starts = model_closes = model_releases = 0;
    check(atst_main(3, rec_args) == 1 && model_starts == 1 && model_closes == 1 &&
          model_releases == 1 && !model_running, "REC closes the started stream if fopen fails");
}

static void record_confirmation(void)
{
    unsigned long got = 0;
    FILE *f = fopen("confirm.tmp", "wb");
    check(f != NULL, "open REC frame fixture");
    if (!f) return;
    ring = (struct rdcu_ring *)arena;
    ring->rd = ring->flags = 0;
    ring->wr = sizeof(capture_frame);
    model_capture_write_fail = 1;
    check(!wav_header(f, 1, 0) &&
          record_frames(f, sizeof(capture_frame), &got) == RDCU_E_IO && got == 0,
          "REC does not count the unflushed frame");
    model_capture_write_fail = model_pending_write = 0;
    fclose(f);
    remove("confirm.tmp");
}

static void pcm_defaults(void)
{
    char *tone_args[] = { "RDCUATST", "TONE" };
    char *rec_args[] = { "RDCUATST", "REC", "atstrec.wav" };
    char *play_args[] = { "RDCUATST", "PLAY", "atstplay.wav" };
    char *boundary_rec[] = { "RDCUATST", "REC", "atstrec.wav", "1", "11", "1" };
    struct auw_fmt fmt;
    unsigned long len = 0;
    unsigned char samples[sizeof(capture_frame)];
    int reset;
    FILE *wav;

    model_key = model_read_error = model_busy = 0;
    model_clock = 0;
    check(atst_main(2, tone_args) == 1 && model_open_ok && model_open_dev == 13 &&
          model_clock - model_started == 56,
          "TONE picks a present playback device and times out on a full ring");
    model_clock = 0;
    check(atst_main(3, rec_args) == 1 && model_open_ok && model_open_dev == 11 && model_clock == 56,
          "REC picks a present recording device and times out on an empty ring");
    check(vol_exists(rec_args[2]) == 0, "REC publishes no file without frames");

    model_boundary = 1;
    model_rate = 1;
    model_clock = 0;
    check(write_pcm(rec_args[2], 8), "write WAV to replace with the boundary recording");
    check(!atst_main(6, boundary_rec), "REC transfers a frame received on the timeout tick");
    wav = fopen(rec_args[2], "rb");
    check(wav && !auw_open(wav, &fmt, &len) && len == sizeof(samples) &&
          fread(samples, 1, sizeof(samples), wav) == sizeof(samples) &&
          !memcmp(samples, capture_frame, sizeof(samples)) && fgetc(wav) == EOF &&
          !ferror(wav) && ftell(wav) == AUW_HEADER + sizeof(samples),
          "REC writes the exact boundary samples and WAV length");
    if (wav) fclose(wav);
    check(!remove(rec_args[2]), "remove boundary recording fixture");

    model_rate = 22050;
    model_format = 0x108;
    model_boundary = 0;
    check(write_pcm_with_size(play_args[2], 8, 4), "write WAV whose data chunk extends past EOF");
    model_starts = model_closes = model_releases = model_file_closes = 0;
    model_error_status = 0;
    check(atst_main(3, play_args) == 1 && model_error_status == RDCU_E_IO &&
          model_open_ok && !ring->wr && !model_starts &&
          model_closes == 1 && model_releases == 1 && model_file_closes == 1,
          "PLAY closes the stream and file on a short sample read without queuing stale bytes");
    check(write_pcm(play_args[2], 4), "write playback fixture");
    model_clock = 0;
    check(atst_main(3, play_args) == 1 && model_open_ok && model_open_dev == 13 &&
          model_clock - model_started == 56, "PLAY opens 22050 Hz 8-bit mono and times out in the drain");
    check(write_pcm(play_args[2], AT_RINGDATA + 4UL), "write queued playback fixture");
    model_boundary = 1;
    model_clock = 0;
    check(!atst_main(3, play_args) && model_played == AT_RINGDATA + 4UL,
          "PLAY transfers the last frame once space opens on the timeout tick");
    model_boundary = 0;
    model_cancel_play = 1;
    check(!atst_main(3, play_args) && model_resets == 1 && model_played == 4 &&
          ring->pos == AT_RINGDATA, "cancelled PLAY reports samples played before discarding queued data");
    check(model_underrun && !(ring->flags & RDCU_RF_UNDERRUN),
          "cancelled PLAY reports the underrun cleared by reset");
    check(write_pcm(play_args[2], 8), "write drain cancellation fixture");
    model_cancel_play = 2;
    check(!atst_main(3, play_args) && model_resets == 2 && model_played == 4 &&
          ring->pos == 8, "key after final PLAY write resets the drain and reports the pre-reset position");
    model_cancel_play = 0;
    check(!remove(play_args[2]), "remove playback fixture");

    model_clock = 0;
    reset = 0;
    ring->wr = 4;
    ring->pos = 0;
    check(wait_drain(&reset) == RDCU_E_XFERTIMEOUT && model_clock == 56,
          "playback drain times out after 55 BIOS ticks");

    model_clock = 0;
    model_finish_at = 55;
    check(!wait_drain(&reset) && model_clock == 56, "playback drain can finish at the timeout boundary");
    model_clock = ring->pos = 0;
    ring->wr = 8;
    model_drain_at = 55;
    model_finish_at = 110;
    check(!wait_drain(&reset) && model_clock == 111, "boundary progress restarts the playback drain deadline");
    model_drain_at = model_finish_at = 0;
}

static void presentation(void)
{
    char names[40], path[64];
    at_srcnames(31, names);
    check(!strcmp(names, "mic,line,cd,aux,mix"), "source list");
    at_srcnames(RDCU_AS_MIC | RDCU_AS_AUX, names);
    check(!strcmp(names, "mic,aux"), "selected source names");
    at_srcnames(0x80, names);
    check(!strcmp(names, "-"), "unknown source bits omitted");
    check(at_percent(32767) == 50 && at_percent(0) == 0 && at_percent(65535U) == 100, "mixer percentages");
    check(at_midi(0x90, 60, 100) == 0x643C90UL, "MIDI message wire order");
    strcpy(path, "C:\\RDCUSB\\RDCUSND.VOL");
    at_directory(path);
    check(!strcmp(path, "C:\\RDCUSB\\"), "settings directory");
    strcpy(path, "C:RDCUSND.VOL");
    at_directory(path);
    check(!strcmp(path, "C:"), "drive-relative settings directory");
    strcpy(path, "RDCUSND.VOL");
    at_directory(path);
    check(!*path, "settings in the current directory");
    check(!strcmp(at_error(RDCU_E_AWAY), "core unavailable") &&
          !strcmp(at_error(-1), "error") && !strcmp(at_error(15), "error"), "driver status text");
    check(!strcmp(at_wav_error(AUW_ETAG), "WAV format must be PCM") &&
          !strcmp(at_wav_error(0), "WAV data length is not a whole number of frames"), "WAV status text");
}

int main(void)
{
    args();
    transfer();
    presentation();
    interruptions();
    tick_rollover();
    command_results();
    mixer_failures();
    list_results();
    record_failures();
    record_confirmation();
    pcm_defaults();
    command_versions();
    printf("atsttest: %u checks, %u failures\n", checks, fails);
    return fails ? 1 : 0;
}
