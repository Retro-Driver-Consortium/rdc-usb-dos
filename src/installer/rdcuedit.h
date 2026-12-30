/*
 * rdcuedit.h - the installer's editing of CONFIG.SYS, SYSTEM.INI and WIN.INI, and the
 * safe replacement of a file, shared by RDCUINS.EXE, RDCUUNI.EXE and the host test
 * (design record 0009, section 2). From WINUSB 1.2's src/tools/winsetup.c (commit 931b07f), its lines
 * placed by scripts/arrival/dos-ranges.json.
 */
#ifndef RDCUEDIT_H
#define RDCUEDIT_H

#include <stdio.h>

#define SYSFILE   "RDCUDOS.SYS"
#define DOSINI    "RDCUSBD.INI"
#define DOSINILOG "RDCUSBD.CRC"
#define CDSYS     "RDCUCD.SYS"
#define CDOPT     "/D:RDCUCD01"
#define MOUSEDRV  "rdcumous.drv"
#define WHEELNAME "RDCUWHL"
#define OWNSEC    "RdcUsb"
#define WHEELSEC  "RdcUsbWheel"
#define COMMDRV   "RDCUCOMM.DRV"
#define COMMHELP  "RDCUCSV.EXE"
enum { COMM_DRIVER, COMM_HELPER, COMM_FILES };
#define COMMSEC   "RdcUsbComm"

/* the sound drivers of Windows 3.x in real and standard mode (design record 0035,
   sections 6 and 7): RDCUSND.DRV is the wave, MIDI and aux driver, RDCUBEEP.DRV is
   Windows 3.0's sound driver */
#define SNDDRV    "rdcusnd.drv"
#define BEEPDRV   "rdcubeep.drv"

/* the program group (design record 0009, section 4.11): WIN.INI's request to RDCUGRP.EXE,
   the group's name in Program Manager, the program, the manual */
#define GRPSEC    "RdcUsbGroup"
#define GRPKEY    "RdcUsbGroupItems"
#define GRPSTARTS "RdcUsbGroupStarts"  /* RDCUGRP's count of the starts that tried */
#define TREE16    "RDCUTR16.EXE"
/* the group's items for the USB Tree and the mixer (drafts, record 0048, section 10.4) */
#define GRP_TREE  "USB Tree"
#define GRP_MIXER "Volume Control"
#define GRPNAME   "RDC USB"
#define GRPEXE    "RDCUGRP.EXE"
#define GRPBASE   "RDCUGRP"
#define MANUAL    "RDCUSB.TXT"

#define MOUSEDESC "USB mouse with wheel (RDC)"
#define DEFMOUSE  "mouse.drv"
#define DEFDESC   "Microsoft, or IBM PS/2"

#define MAXL  4000          /* lines per text file */
#define LMAX  2048          /* characters per line */
#define VMAX  1024          /* INI value buffer */
#define PMAX  128           /* path buffer */

typedef struct {
    char **l;                   /* the lines, and each one's ending: room for cap of them, */
    unsigned char *eol;         /* grown as they come (t_room), so that a small file takes */
    int n, cap;                 /* little of DOS memory */
    unsigned char ctrl_z;       /* a Ctrl-Z ended the file (t_load_marked, ini_load) */
    unsigned char marked;       /* loaded by t_load_marked or ini_load, which keep it */
} TEXT;

/* supplied by the program: a warning, counted */
void warn(const char *msg, const char *arg);

char *skipws(const char *s);
void rtrim(char *s);
int path_join(char *out, const char *dir, const char *name);
const char *base(const char *p);
void dir_of(char *out, const char *path);

TEXT *t_new(void);
void t_free(TEXT *t);
TEXT *t_copy(TEXT *t);
void t_room(TEXT *t, int need);    /* before a line is set past n */
int t_load(TEXT *t, const char *path);
/* t_load for an INI file Setup edits and writes back: a Ctrl-Z that ends the file is kept
   for t_write, and a file with bytes after its Ctrl-Z is INI_NOT_TEXT, left as it was */
int t_load_marked(TEXT *t, const char *path);
int t_write(TEXT *t, FILE *f);
int t_same(TEXT *a, TEXT *b);
unsigned long t_sum(TEXT *t);

/* replacing a file through PATH.$$$ and PATH.RD$ under a journal (design record 0009,
   section 4.4): the staged file made new in one step, NULL where the name is there; a
   file, or a set of them, replaced: 0, or -1 with every file as it was where that could
   be done and the journal kept for tx_recover where it could not; an interrupted run's
   journal acted on: 0, or -1 with what is left reported and the journal kept */
void f_aside(char *out, const char *path, const char *ext);
void f_stage(char *out, const char *path, const char *ext);
FILE *f_create(const char *path);
/* a file's size and CRC-32: 0, or -1 where it cannot be read */
int f_sum(const char *path, long *size, unsigned long *crc);
/* 1 where path, of which size and crc were taken, is another now or is not there; 0 also where
   none were taken (size -1) */
int f_changed(const char *path, long size, unsigned long crc);
/* memory above 1 MB in KB from what each way of asking answered, 0 for no answer: INT 15h
   E801h, its AH=88h, DPMI's count of physical pages, the XMS driver's free memory. Where none
   answers 0, which is taken for a small PC */
unsigned parts_ext_kb(unsigned long e801, unsigned kb88, unsigned long pages, unsigned xms);
int f_replace(const char *jn, const char *path);
int f_replace_all(const char *jn, int n, const char *const *path);
/* the staged and rollback names a run may make beside path (with kept, those of its kept
   original PATH.RDU too), each once: their count; and a file copied in through its staged
   name, no staged file deleted but by the copy and swap that made or took it: 0, or -1 */
int f_derived(char (*out)[PMAX + 4], const char *path, int kept);
int f_put(const char *src, const char *path, int (*copy)(const char *src, const char *dst),
          int (*swap)(const char *path));
int tx_name_ok(const char *path);
extern const char *const tx_any[];
int tx_recover(const char *jn, int (*ok)(const char *path), const char *const *fixed);

/* the uninstaller's files, all replaced or none (design record 0009, section 5.3): un_plan
   set, un_file says and lists what becomes of a file whose edited text is t (changed: the
   edits changed it) and counts it in un_changes; not set, it stages it, between un_begin
   and un_swap. Each 0, or -1; after a -1 of any of the three, un_undo: 0, nothing changed,
   or -1, something left for the next run's tx_recover and un_recover */
#define TXMAX 53                /* CONFIG.SYS, AUTOEXEC.BAT and FreeDOS's two, three INI files for each of 16
                                   Windows 3.x, and IOS.INI of a Windows 95, 98 or ME */
extern int un_plan, un_changes;
void un_reset(void);
int un_file(const char *jn, TEXT *t, const char *path, int changed);
/* The group edit of the detected Windows directory's PROGMAN.INI. */
int un_group_file(const char *jn, TEXT *t, const char *path, int changed);
int un_begin(const char *jn);
int un_swap(const char *jn);
int un_undo(const char *jn);
int un_recover(const char *jn, int (*ok)(const char *path));
/* the program's copy of a file into one made new; its attributes cleared for a rename and
   given back, NULL on the build host */
extern int (*ed_copy)(const char *src, const char *dst);
extern unsigned (*ed_clear)(const char *path);
extern int (*ed_attrs)(const char *path, unsigned *attr);
extern int (*ed_restore)(const char *path, unsigned attr);
extern int ed_moved;    /* a file was renamed: cleared by the caller before a recovery */
/* the program's flush of DOS's buffers and the disk cache, after the journal is closed and
   after each file's two renames; NULL on the build host */
extern void (*ed_flush)(void);
/* a run that replaces nothing (design record 0053, section 12.8; rdcuheld.h), or NULL. seen: the
   name under which a file's newest content is; take: the staged files of n paths kept for the next
   start, in place of the swap; drop: a file deleted at the next start, 0 where it is none of the
   run's; own: 1 for a file that the run may not touch itself */
struct ed_hold {
    const char *(*seen)(const char *path);
    int (*take)(int n, const char *const *path);
    int (*drop)(const char *path);
    int (*own)(const char *path);
};
extern const struct ed_hold *ed_hold;
/* a change made in Windows could not be finished, and this Setup writes every file anew: the
   driver's lines that run RDCUDOX.SYS are read as the driver's (record 0053, section 12.9) */
extern int ed_dox;

/* a test's failure injected: ED_READ a read, ED_RENAME a rename, ED_WRITE a write of the
   journal, ED_REMOVE a delete, ED_STAT an error looking for a file; ED_CREATE is only told
   before a staged file is made */
#define ED_READ   1
#define ED_RENAME 2
#define ED_WRITE  3
#define ED_REMOVE 4
#define ED_CREATE 5
#define ED_STAT   6
#define ED_STEP   7           /* a step of the uninstaller's, or the journal's rename */
#define ED_SCAN_OPEN 8        /* errno to inject on a Setup scan open, or 0 */
extern int (*ed_fault)(int op);

const char *dev_tail(const char *ln, const char *name, char *path);
int dev_line(const char *ln, const char *name, char *path, char *opts);
/* 1 where a line of t loads a driver that makes or compresses disks */
int cfg_disk_line(TEXT *t);
/* 1 where a line with FreeDOS's menu number, ! or ? loads driver name */
int menu_loads(const char *ln, const char *name);
int driver_line(const char *ln, const char *name, char *path);

/* Scan a boot file (kind < 0), WIN.INI (0) or SYSTEM.INI (1). Return 0 for a
   successful scan, 1 for an absent input file, or -1 for a read failure.
   On a match set *part to the basename and found to its file. On a read
   failure set found to the path to report. found holds PMAX + 4 bytes. */
int setup_scan(const char *path, int kind, const char **part, char *found);
extern volatile int setup_critical_seen; /* set by Setup's INT 24h handler */
/* the name of the configuration file in the messages, and whether it is FreeDOS's
   FDCONFIG.SYS, where cfg_add only inserts its own plain line */
extern const char *cfg_name;
extern int cfg_fdos;
/* the switches of the file's first line of the driver into tail; 1 where there is one */
void cfg_cd_carry(TEXT *t);      /* the old CD line's switches and the old driver line's /WINVXD:, from an unread CONFIG.SYS */
int cfg_tail(TEXT *t, char *tail);

#define CFG_NOROOM  (-1)    /* the text has no room */
#define CFG_NOXMS   (-2)    /* no configuration loads an XMS driver: nothing written */
#define CFG_NOPLACE (-3)    /* no one place serves every configuration: nothing written */
#define CFG_LIMIT   (-4)    /* more menu items, commands, INCLUDE= depth or a longer block
                               name than the installer reads, or an INCLUDE= cycle: nothing
                               written */
int cfg_add(TEXT *t, const char *dir, const char *uopts);
/* the built-in part's lines (design record 0058, section 8). What t holds: */
#define LAP_LINE        1       /* a line loads RDCULAP.SYS */
#define LAP_I2C         2       /* and PLATDRV.SYS with its module */
#define LAP_PLAT_OTHER  4       /* a PLATDRV.SYS line that is not ours */
#define LAP_WINHID      8       /* RDC WinHID's old DOS driver */
#define LAP_SERIAL      16      /* our line names a serial touch screen */
#define LAP_KEYS        32      /* our line has /I2CKBD */
int cfg_lap_look(const TEXT *t);
/* 1 for our PLATDRV.SYS line: no other package's */
int cfg_lap_ours(const char *ln);
/* the name of another maker's mouse driver that a DEVICE line of t loads above the place of
   the built-in part's lines, NULL where none does */
const char *lap_mouse(const TEXT *t);
/* 1 where s is what /SERIAL: takes: COM1 to COM4, a comma and the controller's name, then
   optionally a rate and an IRQn (record 0062, section 8) */
#define LAP_SERMAX 32
int lap_serial_ok(const char *s);
int lap_none(const char *s);     /* 1 for the word that drops a serial screen */
/* the /SERIAL: of opts taken out of them, its value into out of LAP_SERMAX bytes: 1 where
   there was one */
int lap_serial_take(char *opts, char *out);
/* Setup's record of the answer, beside the driver (name DRAFT): whether the part was
   chosen, whether the startup file shows it yet, and the switches of its line */
#define LAPANS "RDCULAP.ANS"
#define LAPTMP "RDCULAP.AN$"    /* the same file while it is written */
struct lapans {
    int part, done;             /* done 2: asked for the next start, not seen made */
    char screen[32];            /* a change not done: the serial screen asked for, "none",
                                   or "" where none was asked */
    char opts[128];
    int keys;                   /* the built-in I2C keyboard: LAP_KEYS_ON, _OFF or 0 */
    unsigned mark;              /* the BIOS's mark as _OFF was answered, 0 where unknown */
    int plat;                   /* the platform's line was there, */
    char popts[128];            /* with these switches */
};
int lap_ans_read(const char *dir, struct lapans *a);     /* 1 where there is one, whole */
int lap_ans_write(const char *dir, const struct lapans *a);      /* 0 or -1 */
#define LAP_KEYS_ON  1
#define LAP_KEYS_OFF 2
/* the value of /I2CKBD: on Setup's line, 0 for another */
#define KEYS_ON  1
#define KEYS_OFF 2
#define KEYS_ASK 3
int lap_keys_word(const char *s);
/* the /I2CKBD of opts taken out of them: 1 where there was one, its digits into out of 5
   bytes, "" where it has none */
int lap_keys_take(char *opts, char *out);
/* switches kept in size bytes: as they are where they fit, else /I2CKBD and /SERIAL first and
   whole switches only, a blank between */
void lap_opts_keep(char *to, size_t size, const char *from);
/* a change made at the next start (record 0053, section 12): is, the new startup file's text, is
   made what stands until then: each line of the built-in part's that is new in it is switched off
   by a ';' in the place of its first character, and each line of was's that goes stays in it, on.
   f gets what the next start switches: rest points at what follows that character. How many, or
   -1 where it cannot be said this way, is then not to be saved */
struct lapflip {
    const char *rest;
    char first, on;
    int lines;                  /* how many of the file's lines have that text */
};
int lap_pending(TEXT *is, const TEXT *was, struct lapflip *f, int max, const char *dir);
/* 1 where \COMMAND.COM is there and every SHELL= line of t names a file that is byte for byte that
   one, on the drive drv; root is that drive's name */
int shell_same(const TEXT *t, char drv, const char *root);
/* 1 where a and b have the same lines of the built-in part's two drivers, in the same order */
int lap_lines_same(const TEXT *a, const TEXT *b);
/* a record's answer agrees with the switches it holds */
void lap_keys_agree(struct lapans *a);
/* what cfg_lap_put makes of the lines' /I2CKBD: NULL as they have it, "" dropped, else in
   its place */
extern const char *cfg_lap_keys;
/* 1 where the record a, NULL for none, decides and not the lines; driver: a startup file
   loads RDCUDOS.SYS */
int lap_recorded(const struct lapans *a, int driver);
/* whether the part is ticked, and whether a run with no question takes it: line, a line of
   ours is there; found, a device was found and no other mouse driver stands in the way */
/* 1 where the record a says whether the part is chosen: recorded as above, or a change asked for
   that no line shows */
int lap_decides(const struct lapans *a, int line, int driver);
int lap_box(const struct lapans *a, int line, int driver, int found);
int lap_unasked(const struct lapans *a, int line, int driver, int found, int fresh);
/* rdcuscan.c: a PS/2 pad by the identification its maker answers through the BIOS's pointing
   device calls; 0 also where a mouse driver is there, and in Windows */
int scan_pad_bios(void);
/* the built-in I2C keyboard (record 0061): the BIOS's mark for /I2CKBD:hhhh; 0 where the PC
   has no keyboard controller; and 1 where the K key arrives within 15 seconds, by its letter
   or its place, left called with each second that is left (DOS only, else 0) */
unsigned scan_bios_mark(void);
int scan_kbc(void);
/* 1 where the RDCULAP.SYS in memory types an I2C keyboard now (DOS only, else 0) */
int scan_typed(void);
int scan_letter(void (*left)(int seconds));
/* our lines out of t: how many, each said where tell; opts, of 256 bytes, the switches of
   the first RDCULAP.SYS line that has any */
int cfg_lap_take(TEXT *t, char *opts, int tell);
/* of the last take: the lines of ours had different switches; how many lines of the
   platform's there were, with the first one's switches, which cfg_lap_put gives a new one */
extern int cfg_lap_differ, cfg_lap_plat;
extern char cfg_lap_popts[256];
/* the part's lines after cfg_add. Lines that are there stay, each with its own switches and
   the file in dir, and none is added; where none is, opts and, where i2c is 1, the
   platform's line go before each line of the driver. i2c -1: our platform lines out.
   serial: NULL as the lines have it, "" dropped, else in its place. 0, CFG_NOROOM, or
   CFG_NOPLACE where some configuration would load the driver first; t is then as it was */
int cfg_lap_put(TEXT *t, const char *dir, const char *opts, int i2c, const char *serial);
/* the first configuration that loads the driver without our line, "" for a file with none,
   NULL where each has it */
const char *cfg_lap_missing(TEXT *t);
/* rdcuscan.c: a built-in pad or I2C HID device that the ACPI tables name, SCAN_PAD a PS/2
   pad by its id, SCAN_I2C a HID over I2C device; and memory above 1 MB in KB */
#define SCAN_PAD 1
#define SCAN_I2C 2
unsigned scan_lap(void);
unsigned scan_ext_kb(void);
/* the run's plan for the selectors (design record 0048, section 10.4): 1 where a line of the
   driver that t keeps after cfg_add's plan (edit 1; t as it is, 0) carries a selector of its
   own that selects an image, plus 2 where one carries none; t is not changed. cfg_quiet set:
   cfg_add says nothing */
extern int cfg_quiet;
int cfg_vxd(TEXT *t, const char *dir, int edit);
/* 31 or 30: cfg_add writes that /WINVXD: selector on each configuration's line that has none
   of its own and no /NOVXD; 0 none */
extern int cfg_sel_add;
/* what the driver's lines of t name after cfg_add with uopts, t itself not changed: 1 a line
   selects the 3.1x image, 2 one the 3.0 image, 4 one selects none; a line with /NOVXD counts
   for nothing */
int cfg_sel_image(const char *opts);
int cfg_unserved(TEXT *t, const char *dir, const char *uopts, unsigned long setting);
int cfg_targets(TEXT *t, const char *dir, const char *uopts);
/* each configuration of t that loads the driver (section 10.6): fn given its name ("" with
   no menu) and the switches of the first line of the driver it runs; their count */
int cfg_each(TEXT *t, void (*fn)(void *arg, const char *name, const char *opts), void *arg);
int cfg_del(TEXT *t, char *dir, char drv);

/* the uninstaller (design record 0009, sections 5.1 and 5.2): ans_line's answers */
#define ANS_NO    0
#define ANS_YES   1
#define ANS_OTHER 2         /* neither */
#define ANS_END   3         /* the end of the input */
extern int cfg_nodir;       /* a line of the driver gives no folder of this machine */
extern char cfg_far[PMAX];  /* the folder as that line has it */
void boot_path(char *out, const char *path, char drv);
int dir_local(const char *dir, const char *full);
int t_names(TEXT *t, const char *name);
void uni_dir(char *dir, const char *own, const char *def, int there, int named);
int ans_line(FILE *f);

/* Setup's /Q (design record 0048, section 10.2): a routine line is printed through say(),
   which prints nothing while ed_quiet is set; questions, warnings, failures and the last
   line, which gives the outcome, are printed with printf and always appear */
extern int ed_quiet;
void say(const char *fmt, ...);

int cfg_check(TEXT *t);

/* the CD device (design record 0009, section 4.10): RDCUCD.SYS right after each line of
   the driver; LASTDRIVE=Z where CONFIG.SYS has no LASTDRIVE line; MSCDEX's line in
   AUTOEXEC.BAT with /D:RDCUCD01 and /L: past the driver's reserved letters (roadmap
   question 180, (b)); their removal read against the kept original, NULL where none is
   kept. Each CFG_NOROOM where the text has no room, the text then as it was */
int cfg_cd(TEXT *t, const char *dir);
int cfg_lastdrive(TEXT *t);
int cfg_lastdrive_del(TEXT *t, TEXT *orig);
int opt_units(const char *opts);
int aut_ours(TEXT *t);
#define AUT_NOPROG 1        /* no MSCDEX line and no MSCDEX.EXE: nothing written */
int aut_add(TEXT *t, const char *mscdex, int letter, int *lhave);
int aut_del(TEXT *t, TEXT *orig);

/* RDCUWAPI.COM, WINUSB's programming interface for the driver (design record 0007, section
   15; questions 807 to 810): its line in AUTOEXEC.BAT, the installation folder's program
   after the leading ECHO, REM and empty lines; the first line that runs it already given
   the folder's program, with what is before and after the program's word kept; every line
   that runs it taken out by the uninstaller. aut_wapi_has 1 where a line runs it;
   aut_wapi 0, or CFG_NOROOM with the text as it was; aut_wapi_del the lines taken out */
#define WAPICOM   "RDCUWAPI.COM"
int aut_wapi_has(TEXT *t);
int aut_wapi(TEXT *t, const char *dir);
int aut_wapi_del(TEXT *t);

/* The template's commented assignments supply the key order and defaults. */
int ini_set_key(TEXT *t, TEXT *sample, const char *key, const char *value, int *written);
int ini_add_blocks(TEXT *t, TEXT *sample);
#define INI_NOT_TEXT (-2)
/* Setup's notice for an INI file t_load_marked gives INI_NOT_TEXT, with its path */
#define INI_TAIL_NOTICE "  %s has text after its end mark (Ctrl+Z): left as it was\n"
int ini_load(TEXT *t, const char *path);
struct ini_switch {
    const char *name;           /* includes ':' for a value taken from the tail */
    const char *key;
    const char *value;          /* NULL takes the tail value */
    unsigned mask;              /* nonzero combines controller disable bits */
};
/* Move validated switch groups into an empty pairs list. Report a group
   that must stay on DEVICE. replace_at is the offset of /O text, or zero
   to keep unmapped switches throughout. */
int ini_move_switches(char *tail, const struct ini_switch *map, TEXT *pairs, int replace_at);
int ini_queue_pair(TEXT *pairs, const char *pair);
const char *ini_pair_error(const char *pair);
int ini_apply_pair(TEXT *t, TEXT *sample, const char *pair, int *written);
/* the optional parts of the driver (design record 0055), in the order Setup lists them */
#define PART_SER   1
#define PART_SND   2
#define PART_CAM   4
#define PART_TB    8
#define PART_XFER  16
#define PART_BT    32
#define PART_ALL   63
#define PART_COUNT 6
/* the built-in part (record 0058): in the list, the question and the window beside the six,
   with no key in the settings file; it is its lines in CONFIG.SYS */
#define PART_LAP   64
#define PART_ROWS  7

/* The parts a new installation starts with (design record 0055, section 9): every part the
   computer can use, ext_kb being its memory above 1 MB and tb 1 where it has a Thunderbolt
   or USB4 host interface. The programs' own transfers start clear. A part added to the
   table above gets its rule here */
#define PARTS_BIG_KB 15360U     /* sound and cameras: 16 MB of memory */
unsigned parts_new_install(unsigned ext_kb, int tb);
/* 1 where Windows 3.x in 386 enhanced mode may no longer start with the driver loaded: below
   6 MB of memory, whatever parts are chosen, since the driver takes what is free there
   (record 0055, section 11) */
int parts_small_pc(unsigned ext_kb);
/* 1 where the DOS driver does not load with these parts: sound or cameras below 8 MB */
int parts_no_load(unsigned ext_kb, unsigned mask);

/* "ALL", "NONE" or SER,SND,CAM,TB,XFER,BT: 0, or -1 for anything else */
int parts_list(const char *s, unsigned *mask);
/* the choice as /PARTS: takes it, into out of 28 bytes */
void parts_text(unsigned mask, char *out);
/* the answer to Setup's question: Enter keeps now, 0 none, A all, else the numbers 1 to 6 */
int parts_answer(const char *line, unsigned now, unsigned *mask);
/* the parts the switches of Setup need: /STD, /COMM and /WAPI */
unsigned parts_implied(unsigned mask, int std, int comm, int wapi);
/* the parts the settings file has loaded */
unsigned parts_present(TEXT *t);
/* the parts an installation has: its settings file (NULL where it has none) less the
   switches on its driver line */
unsigned parts_current(TEXT *t, const char *tail);
/* the switches of the parts, for taking them off an earlier driver line */
extern const struct ini_switch part_switches[];
/* the choice written into the settings file: 0, or -1 */
int parts_write(TEXT *t, TEXT *sample, unsigned mask, int *written);

int ini_number_value(TEXT *t, const char *key, unsigned long *value);
int ini_save(const char *jn, const char *path, TEXT *t, int had);
int ini_save_config(const char *jn, const char *path, TEXT *t, int had,
                    const char *cfg, TEXT *config, int fresh);
int ini_restore_pending(const char *path);
int ini_restore(const char *jn, const char *path, int keep);

int ini_sec(TEXT *t, const char *sec);
/* each 0, or -1 when the text has no room: then the edit is abandoned, not saved.
   sys_install's second argument says which sound drivers were copied into Windows'
   SYSTEM directory: 'w' RDCUSND.DRV, 'b' RDCUBEEP.DRV, both on Windows 3.0 where the
   package has them; NULL or "" leaves every sound line alone. */
int sys_install(TEXT *t, const char *snd);
extern int (*comm_fullpath)(const char *path, char *out);
int comm_enhanced(const char *win, int (*has_file)(const char *dir, const char *name));
/* 1 to install the driver with the edit, 0 to leave the selection, -1 on edit failure. */
int comm_install(TEXT *t, const char *win, int destination_exists);
int comm_sources_ready(const char *const *src);
/* Preparation reports file errors itself. An edit failure still needs a notice. */
#define COMM_PREP_REPORTED (-2)
int comm_prepare(TEXT *t, const char *win, const char *const *src, const char *const *dst);
int comm_save(const char *jn, TEXT *t, const char *ini, int fresh,
              const char *const *src, const char *const *dst, int (*ok)(const char *path));
const char *comm_swap_notice(int result);
/* Read the package path after journal recovery: 1 pending, 2 final only,
   3 keep, 0 absent, -1 error. With keep set, retire all three records in order. */
#define UN_PACKAGE_FINAL 2
#define UN_PACKAGE_KEEP 3
int un_package_read(const char *jn, char *dir);
int un_package_finish(const char *jn, int keep);
/* Apply the confirmed plan; -2 means the first transaction was undone,
   -1 means removal is incomplete. With keep set, dir is the pending package
   path or empty. remove_pkg returns a file count or an error. remove_last
   receives that count and may delete the uninstaller after the pending record is gone. */
int un_apply(const char *jn, const char *cfg, const char *dir, int keep, int defer_cfg,
             int (*edit)(void), int (*edit_cfg)(const char *),
             void (*remove_windows)(void), int (*cleanup)(void),
             int (*remove_pkg)(const char *), int (*remove_last)(const char *, int),
             int (*restore_ini)(const char *));
int comm_file_state(const char *path);
int comm_delete(const char *path);
int comm_delete_files(const char *const *dst, int files);
int comm_finish(TEXT *t, const char *win);
int comm_referenced(TEXT *t, const char *win, const char *target_win);
/* whether a line of t names the communications driver or its helper, by any path or none */
int comm_wide(TEXT *t);
/* 1 where a file of win's keeps target_win's communications pair, or cannot be read: a line of
   SYSTEM.INI that names target_win's driver by its path, or the helper by any path or none, or a
   line of WIN.INI, PROGMAN.INI or IOS.INI that names either in any way (of ini alone where not
   NULL). own 0 passes over the sections of WIN.INI that a cleanup of win takes out */
int comm_names_in(const char *win, const char *ini, const char *target_win, int own);
/* the startup file path read as it is, before any edit: each Windows driver of the package that
   a line names is marked as named (un_ref). 1 where a line names the communications driver or its
   helper, or the file cannot be read */
int un_ref_startup(const char *path);
/* the same for every startup file in root, the boot drive's (FreeDOS's own, which no edit is made
   of, for every watched file), and for IOS.INI in w9, the Windows 95
   or later one that starts from it ("" or NULL none) */
int un_refs_startup(const char *root, const char *w9);
/* the package's Windows drivers that win's INI files name still once its cleanup has taken
   Setup's sections and values out, marked as named: for a win this run cleans */
void un_refs_left(const char *win);
extern int comm_restored;
int snd_install(TEXT *t, const char *snd);
/* design record 0055, 3.1: the sound drivers for 386 enhanced mode, beside another driver
   where Windows takes several. snd as sys_install's. replace says whether Windows 3.0's one
   sound.drv may be given to RDCUBEEP.DRV in place of file */
int snd_beside(TEXT *t, const char *snd, int (*replace)(const char *file));
/* 1 where a line of SYSTEM.INI gives sound to this package's drivers */
int snd_ours(TEXT *t);
/* what snd_install or snd_beside did, taken back; a key changed since is left as it is */
int snd_off(TEXT *t, const char *win);
int win_install(TEXT *t, const char *wheel);
int sys_remove(TEXT *t, const char *win);
/* design record 0054: [386Enh] device= of RDCUBTB.386, whose full path is vxd. bt_install
   puts the one line there, or takes it out where another program's VxD already is device
   3D34h (USBWIN.386). bt_remove takes it out, but keeps it where a Bluetooth stack's own
   lines are still there, which stops Windows at its start without that device. bt_named:
   1 where the text holds a line or a mark of this package's bridge. -1: no room */
#define BTVXD "RDCUBTB.386"
int bt_install(TEXT *t, const char *vxd);
int bt_remove(TEXT *t, const char *win);
int bt_named(TEXT *t);
/* the line of key in [sec], its value into val where given; -1 missing, -2 too long */
int ini_find(TEXT *t, const char *sec, const char *key, char *val);
int win_remove(TEXT *t, const char *unused);
/* where set, given WIN.INI's text after win_remove's edit of the Windows in win (ini_unedit) */
extern void (*ed_win_lines)(TEXT *t, const char *win);
/* Run the uninstall edit, using the kept original for WIN.INI's empty keys. */
int ini_unedit(TEXT *t, const char *path, int (*fn)(TEXT *, const char *), const char *arg);
/* the program group: the request and RDCUGRP.EXE in run= (spec: the items, a NUL, then
   RDCUGRP.EXE's path), each 0 or -1 as above; pm_remove takes each [Groups] key of
   win's PROGMAN.INI that names one of pm_files out, and its number out of [Settings] Order; grp_named: 1 where a Program
   Manager group file's first n bytes are a group of that name */
int grp_install(TEXT *t, const char *spec);
int pm_remove(TEXT *t, const char *win);
/* the group files a removal deletes, "" for none, of every installation it cleans: an entry
   that named one of them would name none after it */
extern char (*pm_files)[PMAX];
extern int pm_nfiles;
/* the group file a [Groups] value names, in win where it has no folder, on win's drive where
   it has no drive: 1, or 0 where it is too long */
int pm_file(const char *win, const char *val, char *file);
/* the first [Groups] key of win's PROGMAN.INI that names file: 1, 0, or -1 where PROGMAN.INI
   cannot be read */
int pm_entry(const char *win, const char *file, char *key);
/* whether win's PROGMAN.INI names file, joined with what is known (was): 1 one does, -1 one
   cannot be read, 0 neither */
int grp_named_by(const char *win, const char *file, int was);
int grp_named(const unsigned char *b, unsigned n, const char *name);
int grp_key(TEXT *t, int i, char *key, char *val);
int grp_cmd_ok(const char *command);
/* 1 where a group file is of the package's name and every one of its items is Setup's own
   (rdcugrpf.h): else it is not deleted */
int grp_made(const char *file);
/* IOS.INI: the driver's line in [SafeList] (design record 0009, section 4.2); ios_has 1 where
   it is there */
#define IOSSEC    "SafeList"
#define IOSLINE   SYSFILE "\t; RDC USB DOS driver: gives the USB controllers to Windows at its start"
int ios_has(TEXT *t);
int ios_install(TEXT *t, const char *unused);
int ios_remove(TEXT *t, const char *unused);
extern int mouse_restored;
extern char mouse_old[VMAX];
/* after sys_remove: no [drivers] line, whatever its key, names RDCUSND.DRV, so its file
   in Windows' SYSTEM directory may go; the same for RDCUBEEP.DRV and [boot] sound.drv */
extern int snd_restored, beep_restored;
/* 1 for RDCUMOUS.DRV, RDCUSND.DRV or RDCUBEEP.DRV where any SYSTEM.INI sys_remove read since
   un_reset still names it, by any path: the uninstaller keeps that file wherever it would
   delete it, in each Windows' SYSTEM directory and in the installation folder */
int drv_named(const char *file);

/* The package's files in the installation folder dir.  names is Setup's list of its files,
   NULL-terminated; the manual, the state, the log and the settings file are handled here.
   un_package_count: the files a removal started now deletes, the uninstaller among them;
   *log_new is set where there is no log yet (the run makes one, deletes it and does not
   count it).  un_package_remove: all of them but the uninstaller uni, which the caller
   deletes last with un_file_remove; the number deleted, or -1 */
int un_package_count(const char *dir, const char *const *names, int *log_new);
int un_package_remove(const char *jn, const char *dir, const char *const *names,
                      const char *uni, int log_new);
int un_file_remove(const char *dir, const char *name, int *n);
/* the package's files the uninstaller may delete (a NULL-ended list, at most 32), watched
   in the final text of every file un_file stages or leaves: un_ref is 1 for one a line
   still names (names_file, comments included), which the uninstaller then keeps; un_reset
   and un_watch clear what was seen. drv_named answers un_ref's 1 too */
void un_watch(const char *const *names);
int un_ref(const char *file);

/* Setup's own state, RDCUINS.INI in the installation folder, and its account, RDCUINS.LOG
   (design record 0048, sections 10.1 and 10.3; both names DRAFT). Only Setup and the
   uninstaller write them, and no driver reads them. The state is read strictly: a line
   that is not a section, a key or a comment, a section other than the five, one given
   twice, a key repeated or outside a section, a version that is not four numbers, a path
   that is not absolute, or Windows keys not numbered 1 to n makes it damaged. The keys of
   [RdcUsbWritten], [RdcUsbOriginals], [RdcUsbGroupFiles] and [RdcUsbTries] (each named by
   an absolute path) are held and written back as they were read. */
#define STFILE    "RDCUINS.INI"
#define STLOG     "RDCUINS.LOG"
#define ST_SETUP  "RdcUsbSetup"
#define ST_VER    "RdcUsbSetupVersion"
#define ST_WIN    "RdcUsbSetupWindows"
#define ST_MAXWIN 16            /* the uninstaller's limit (design record 0009, section 5) */
#define ST_MAXE   96            /* the keys of the other sections together */
#define ST_DAMAGED (-2)
enum { STS_SETUP, STS_WRITTEN, STS_ORIGINALS, STS_GROUPS, STS_TRIES, STS_N };
struct st_entry {
    unsigned char sec;          /* STS_WRITTEN to STS_TRIES */
    char key[PMAX];
    char val[PMAX + 24];
};
typedef struct {
    unsigned long ver[4];       /* the version installed */
    int nwin;                   /* the Windows installations set up, in order */
    char win[ST_MAXWIN][PMAX];
    int n;                      /* the keys of the other sections, in the order read */
    struct st_entry e[ST_MAXE];
} STATE;
/* four unsigned decimal numbers parted by dots, no sign and no leading zero: 0, or -1 */
int st_vparse(const char *s, unsigned long *v);
/* -1, 0 or 1 as a is older than, the same as or newer than b, most significant first */
int st_vcmp(const unsigned long *a, const unsigned long *b);
void st_vtext(char *out, const unsigned long *v);
/* an absolute path: a drive letter, a colon and a slash, then no control character */
int st_path_ok(const char *p);
STATE *st_new(void);
void st_free(STATE *s);
/* 0 read, 1 there is no state file, -1 it cannot be read, ST_DAMAGED */
int st_read(const char *path, STATE *s);
/* the text of the state, as st_save writes it: 0, or -1 with no room */
int st_text(STATE *s, TEXT *t);
/* the state written through its staged file in a journal transaction of its own (design
   record 0009, section 4.4): 0 written, or already holding that text; -1 the file as it was,
   or the journal kept for the next run's recovery */
int st_save(const char *jn, const char *path, STATE *s);
/* the Windows list: st_win the index of dir, or -1; st_add_win 1 added, 0 listed already,
   -1 the list full; st_del_win 1 taken off, 0 not listed */
int st_win(STATE *s, const char *dir);
int st_add_win(STATE *s, const char *dir);
int st_del_win(STATE *s, const char *dir);
/* from's Windows installations and keys added to s's: 0, or -1 no room for one
   of them, the others added. Of a key in both s's stays, but for written bytes where from's are
   those of the file as it is, and an original that from took; a done mark of either goes */
int st_merge(STATE *s, const STATE *from);
/* the recorded installations a probe finds with nothing pending taken off, in memory: their
   count. pending gives win_pending's answer */
int st_prune(STATE *s, int (*pending)(const char *dir));
/* of the n directories, those the list does not hold yet: their count */
int st_new_count(STATE *s, const char *const *dirs, int n);

/* what is left of this package in a Windows installation (design record 0048, section 10.1,
   pending cleanup), the one rule both for the choice of what is cleaned and for pruning:
   WIN_LEFT where its WIN.INI or SYSTEM.INI has one of the package's sections (the
   communications record [RdcUsbComm] by comm_left's rules) or one of the
   package's values that the uninstaller takes out, its PROGMAN.INI names a group file of
   the package's group (none after a done mark); else WIN_FILES (incomplete) where the group
   file the state records is there, or its SYSTEM folder holds one of the package's
   drivers that no line of its WIN.INI or SYSTEM.INI names, nor one the uninstaller keeps
   that file for wherever it is (drv_named); else WIN_KEPT (retained) where it holds only
   such drivers that a line still names (win_kept_files lists them); else
   WIN_CLEAN. WIN_GONE where the folder has no WIN.INI; -1 where a file cannot be read */
#define WIN_CLEAN 0
#define WIN_LEFT  1
#define WIN_GONE  2
#define WIN_KEPT  3
#define WIN_FILES 4
int win_pending(const char *win);
const char *win_kept_files(void);
#define WIN_TODO(p) ((p) == WIN_LEFT || (p) == WIN_FILES)

/* the uninstaller's choice of what it cleans in one run (section 10.1): of n installations
   (rec[i] 1 for one the state records, state[i] win_pending's answer), those with cleanup
   pending, in this order: those with entries left, recorded ones first, then the incomplete
   ones, recorded first; at most max, their indexes in order. Returns how many are taken;
   *todo is how many have cleanup pending in all */
int un_choose(const int *state, const unsigned char *rec, const int *tries, int n, int max,
              int *order, int *todo);
/* the batches that took win and left it pending, [RdcUsbTries]: how many; one more counted
   (more 1) or the count taken out (0), in memory; every count taken out, which Setup does */
int st_tries(STATE *s, const char *win);
void st_tried(STATE *s, const char *win, int more);
void st_tries_out(STATE *s);
/* the references of an installation this run does not clean (section 10.1, references before
   deletion): every line of its WIN.INI, SYSTEM.INI and PROGMAN.INI looked at as un_scan looks at the files
   the run writes, so that a package file one of them names is kept. 0, or -1 where one of
   them cannot be read, and then every watched file counts as named (un_refs_all) */
int un_refs_in(const char *win);
/* where set, win_pending's question whether another installation keeps win's communications
   pair (comm_names_in) */
extern int (*ed_comm_kept)(const char *win);
void un_refs_all(void);

/* the run's state for the rules of section 10.3, set by the program: NULL leaves the edits
   as the host model of each edit alone has them; st_curpath "" keeps it in memory only.
   st_find gives the index of a key in a section, or -1; st_set 0, or -1 with no room;
   st_unset 1 where it took a key out */
extern STATE *st_cur;
extern char st_curpath[PMAX];
int st_find(STATE *s, int sec, const char *key);
/* the package's staged copies named before the first is made, so that the next run's
   recovery deletes those of a run cut short: 0, or -1 with no note left */
int pk_note(const char *jn, int n, const char *const *path);
void pk_note_gone(const char *jn);
/* 1 where the state in use records dir as a folder Setup installed into */
int st_installed(const char *dir);
/* LASTDRIVE=Z recorded as Setup's own line, and whether the line of cfg may be taken out:
   where Setup recorded it, or kept the original from before its first edit */
void st_lastdrive(const char *jn, const char *cfg);
int st_lastdrive_ours(const char *cfg);
/* 1 where the INI file's [sec] key holds value, case not counted */
int ini_is(const char *path, const char *sec, const char *key, const char *value);
int st_set(STATE *s, int sec, const char *key, const char *val);
int st_unset(STATE *s, int sec, const char *key);
/* st_cur saved where st_curpath names a file: 0, or -1 */
int st_keep(const char *jn);
/* "size crc" as [RdcUsbWritten] holds it: 0, or -1 */
int st_sizecrc(const char *v, long *size, unsigned long *crc);
/* the originals (section 10.3): before a first edit of path, 1 where its .RDU is to be taken
   (none there: the mark taken saved first, in its own transaction), 0 where it is left (an
   .RDU there, marked kept where it had no mark), -1 where the state could not be saved */
int st_original(const char *jn, const char *path);
/* the written bytes (section 10.3): path's size and CRC-32 recorded after its edit, in a
   transaction of its own: 0, or -1 */
int st_wrote(const char *jn, const char *path);

/* a saved value of the slot ('m' [boot] mouse.drv, 's' [boot] sound.drv, 'c' [boot]
   comm.drv, 'd' a [drivers] key) valid for Windows in win (section 10.3): Windows' own driver
   for the slot, a driver file in win's SYSTEM folder of no rdc package, or PLATMOU.DRV or
   RDCMOU.DRV there whose owner file (ed_platown, ed_hidown: their paths, "" none) still
   lists it; an empty value (absent) always. 1 valid, 0 not */
extern char ed_platown[PMAX], ed_hidown[PMAX];
int sav_valid(const char *win, int slot, const char *v);

/* the group file record (section 10.1): settled for win before its group cleanup. GS_NONE no
   record, GS_KEEP the record's file still named and unchanged (the cleanup as built, the
   record kept), GS_LEFT named and changed (left), GS_GONE not named and unchanged (to be
   deleted), GS_STAY not named and changed or gone (left), GS_DONE a done mark (no group of
   win is the package's); file the recorded path; -1 unreadable */
#define GS_NONE 0
#define GS_KEEP 1
#define GS_LEFT 2
#define GS_GONE 3
#define GS_DONE 4
#define GS_STAY 5
int grp_settle(const char *win, char *file);
/* the record written for win before the edit of its PROGMAN.INI, where the state is saved
   to a file (st_curpath): 0, or -1 */
int grp_record(const char *jn, const char *win, const char *file);
/* the record replaced by a done mark (done 1) or taken out (0) for win, saved: 0, or -1 */
int grp_unrecord(const char *jn, const char *win, int done);
/* GS_GONE's file deleted, then the record replaced by a done mark: 0, -1 where the state
   cannot be saved, 1 where the file cannot be deleted (said; the record kept for the next
   run, and un_left set). un_left: a file in a Windows folder is left for the next run to
   delete, so the state is not deleted with the package's files and the removal is not done */
extern int un_left;
/* the package's driver name deleted from win's SYSTEM folder: 0, also where it is not there,
   or 1 where it cannot be (said, un_left set) */
int drv_remove(const char *win, const char *name);
int grp_gone(const char *jn, const char *win, const char *file);
/* 1 where another Windows installation's PROGMAN.INI still names win's group file, which is
   then kept and said to be, its record a done mark. GRP_LATER where that installation is one a
   later run cleans: the record stays, for that run to delete the file with the last entry.
   -1 where one cannot be read, and so may name it: kept, the record too, for a later run
   (un_left). ed_grp_kept answers it, NULL: none does */
extern int (*ed_grp_kept)(const char *win, const char *file);
int grp_shared(const char *win, const char *file);
#define GRP_LATER 2
#define GRP_SHARED "  %s is kept: another Windows installation names it\n"
#define GRP_UNREAD "  %s is kept: a Windows installation that may use it cannot be read\n"
/* 1 where file is right in win's folder, where Program Manager makes its group files */
int pm_in_win(const char *win, const char *file);
/* the watched files the lines of path name marked as named (un_refs_in's, for one file): 0, also
   where it is not there, or -1 where it cannot be read */
int un_ref_file(const char *path);
/* before Setup asks for a new group for win: a file whose removal did not finish deleted (not
   one that another installation names or may name: 1, its record kept), and
   the record or done mark taken out, so that the new group is the package's: 0, 1 where
   that cannot be settled (warned: no group is to be asked for), -1 where the state cannot be
   saved */
int grp_fresh(const char *jn, const char *win);

/* the preflight's state and version test (design record 0048, section 10.1), after
   recovery and before any change: the state in dir read into s and compared with this
   Setup's version, the outcome said. 0 go ahead (s holds the state, or is empty for a new
   or an earlier unversioned installation, *legacy set for the latter), 1 the state cannot
   be read or is damaged, 6 a newer version is installed */
#define ST_REFUSE_NEWER 6
int st_check(const char *dir, STATE *s, int *legacy);

/* RDCUSND.VOL holds the user's mixer settings: 1 where a package file is kept as it is,
   since it is there already and is never replaced (section 10.1) */
int pkg_keep(const char *name, int there);

/* the log: lg_open names it (NULL or "" stops it), lg adds one line ended by CR LF, opened
   and closed each time; a log that cannot be written gives one warning, then no more lines */
void lg_open(const char *path);
void lg(const char *fmt, ...);

/* the journal's state for RDCUINS /SHOW (section 10.3), by the checks recovery makes, with
   nothing acted on and nothing of recovery's printed: TXS_NONE, TXS_SETTLE where recovery
   would settle an interrupted run, TXS_REFUSE where it would refuse */
#define TXS_NONE   0
#define TXS_SETTLE 1
#define TXS_REFUSE 2
int tx_state(const char *jn, int (*ok)(const char *path), const char *const *fixed);
/* the uninstaller's hook after its edits of every Windows installation are made, and
   before the package's files go: the state's list updated. NULL: nothing; -1 stops */
extern int (*un_state)(void);
/* /SHOW's report of the state in dir (section 10.3): the versions, the recorded Windows
   installations and those found set up but not recorded (found, n of them), each kept
   original beside the files Setup edits (boot the boot drive's letter, w9 the Windows 95,
   98 or ME folder or ""); its own output, out */
void st_show(FILE *out, const char *dir, char boot, const char *w9,
             const char *const *found, int n);

#endif
