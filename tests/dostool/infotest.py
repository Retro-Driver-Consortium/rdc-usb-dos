#!/usr/bin/env python3
"""Run the DOS tool's adapter code with a host compiler and a stub transport."""

import argparse
import re
import subprocess
from pathlib import Path


def extract(pattern, text):
    match = re.search(pattern, text, re.M | re.S)
    if not match:
        raise ValueError(f"DOS adapter test could not find {pattern}")
    return match[0]


def host_program(source, driver, calls):
    defines = "\n".join(re.findall(
        r"^#define (?:MIN\(a, b\)|RDCUTRDO_DOS_ALLOC|BIGSZ|TEXTSZ) .*", source, re.M))
    views = "\n".join(extract(pattern, source) for pattern in (
        r"^static void put_text\(.*?^static struct sbuf console = .*?;",
        r"^static int show_tree\(.*?^}", r"^static int show_tbt\(.*?^}",
        r"^static unsigned w16\(.*?^static int show_descriptors\(.*?^}",
    ))
    driver_reply = "\n".join(extract(pattern, driver) for pattern in (
        r"^static unsigned short small\(.*?^}", r"^static unsigned long bytes_of\(.*?^}",
        r"^static int room\(.*?^}", r"^static unsigned short api_tree\(.*?^}",
        r"^static unsigned short api_tbtree\(.*?^}", r"^static unsigned short api_desc\(.*?^}",
    ))
    camera_case = extract(r"^    case 'c':\n.*?(?=^    case)", source)
    camera_adapter = extract(r"^static volatile unsigned cam_interrupted;.*?(?=^int main)", source)
    request_helpers = extract(r"^int rc_once\(.*?(?=^void rc_tick_start)", calls)
    call = extract(r"^static int call\(.*?^}", source)
    failed = extract(r"^static int failed\(.*?^}", source)
    usage = extract(r"^static void usage\(.*?^}", source)
    id_parsers = "\n".join(extract(pattern, source) for pattern in (
        r"^static int device_id\(.*?^}", r"^static int eject_arg\(.*?^}",
    ))
    id_switch = extract(r"^static int id_switch\(.*?^}", source)
    return r"""
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcucall.h"
#include "rdcudesc.h"
#include "rdcucamt.h"
#include "rdcufmt.h"
#define __far
#define EX_OK 0
#define EX_NODEV 3
#define EX_AWAY 2
#define copy memcpy
#define zero(p, n) memset(p, 0, n)
#define _fmemcpy memcpy
""" + defines + r"""
static unsigned char workspace[RDCUTRDO_DOS_ALLOC], *big = workspace;
static struct rdcu_apireq req;
static unsigned char device[18], config[25 * 1024];
static struct rdcu_usbnode usb[32768U / sizeof(struct rdcu_usbnode)];
static struct rdcu_tbnode tb[32768U / sizeof(struct rdcu_tbnode)];
static unsigned nodes;

static unsigned rdcu_api_tree(struct rdcu_usbnode *out, unsigned n)
{
    if (out) memcpy(out, usb, n * sizeof(*out));
    return nodes;
}

static unsigned rdcu_api_tbt(struct rdcu_tbnode *out, unsigned n)
{
    if (out) memcpy(out, tb, n * sizeof(*out));
    return nodes;
}

static int rdcu_api_desc(unsigned long id, const unsigned char **dev,
                        const unsigned char **cfg, unsigned *len)
{
    if (id != 7) return 0;
    *dev = device;
    *cfg = config;
    *len = sizeof(config);
    return 1;
}
""" + driver_reply + r"""

static int view_failed(int r) { return r; }

static unsigned busy_fn, waits, stops, frame_gone;
static void tick_wait(void *ctx) { (void)ctx; waits++; }

/* Represent DOS far pointers as offsets within the tool's workspace. */
#define FP_SEG(p) ((p) != NULL)
#define FP_OFF(p) ((p) ? (unsigned)((unsigned char *)(p) - big) : 0)

static unsigned call_api(struct rdcu_apireq *q, void *ctx)
{
    unsigned char *buf = q->buf ? big + (q->buf & 0xFFFFU) : NULL;
    unsigned cap = q->buflen;
    (void)ctx;
    if (q->fn == busy_fn) {
        busy_fn = 0;
        return RDCU_E_BUSY;
    }
    if (q->arg2) return RDCU_E_IO;
    switch (q->fn) {
    case RDCU_FN_USBDESC: return api_desc(q, buf);
    case RDCU_FN_USBTREE: return api_tree(q, buf);
    case RDCU_FN_TBTREE: return api_tbtree(q, buf);
    case RDCU_FN_CAM_DEVS:
        memset(buf, 0, RDCU_CAMDEV_BYTES);
        q->retlen = RDCU_CAMDEV_BYTES;
        break;
    case RDCU_FN_CAM_MODES:
    case RDCU_FN_CAM_START:
        break;
    case RDCU_FN_CAM_STOP:
        stops++;
        break;
    case RDCU_FN_CAM_FRAME:
        if (q->arg1 == 0) {
            memset(buf, 0, cap);
            buf[RDCU_FRAME_SIZE] = 4;
            buf[RDCU_FRAME_TYPE] = RDCU_CAM_MJPEG;
            buf[RDCU_FRAME_BYTES] = 0xFF;
            buf[RDCU_FRAME_BYTES + 1] = 0xD8;
            q->retlen = RDCU_FRAME_BYTES + 2;
        } else {
            if (frame_gone) return RDCU_E_NODEV;
            buf[0] = 0xFF;
            buf[1] = 0xD9;
            q->retlen = 2;
        }
        break;
    default:
        return RDCU_E_IO;
    }
    return RDCU_E_OK;
}
""" + request_helpers + call + "\n" + views.replace("failed(", "view_failed(") + r"""

static int tree_output(int type, int near_limit, int expected)
{
    static char formatted[128 * 1024];
    struct sbuf s;
    unsigned i, bytes = type == 'b' ? sizeof(tb[0]) : sizeof(usb[0]);
    nodes = near_limit ? 32768U / bytes - 1 : 24576U / bytes + 1;
    for (i = 0; i < nodes; i++) {
        if (type == 'b') {
            tb[i].type = RDCU_TN_ROUTER;
            tb[i].depth = 15;
            tb[i].route_lo = i;
            sprintf(tb[i].name, "USB4 test router %u", i);
        } else {
            usb[i].type = RDCU_UN_DEV;
            usb[i].depth = 25;
            usb[i].id = (unsigned short)i;
            usb[i].port = (unsigned char)i;
        }
    }
    if (!expected) return type == 'b' ? show_tbt(1) : show_tree(1);

    sb_init(&s, formatted, sizeof(formatted));
    if (type == 'b') {
        win_tbt(&s, tb, nodes, 1);
    } else {
        sb_printf(&s, "USB tree (device id in brackets)\n");
        for (i = 0; i < nodes; i++) {
            sb_printf(&s, "[%3u] ", usb[i].id);
            win_node_line(&s, &usb[i]);
            sb_printf(&s, "\n");
        }
    }
    /* Both cases exercise text larger than the old 16 KB buffer. */
    if (s.len <= 16384U || s.left <= 1) return 1;
    for (i = 0; i < s.len; i++)
        if (formatted[i] != '\r') putchar(formatted[i]);
    return 0;
}

static int camera_switch(int argc, char **argv)
{
    return argc == 2 && !strcmp(argv[0], "0") && !strcmp(argv[1], "PHOTO.JPG");
}

static int dispatch(int argc, char **argv)
{
    int i = 1;
    char *a = argv[i];
    switch (a[1] | 0x20) {
""" + camera_case.replace("return cameras", "return camera_switch") + r"""
    }
    return 0;
}

#define EX_USAGE 1
static unsigned usages;
static long desc_id;
static const char *ejected;
static int desc_switch(unsigned long id) { desc_id = (long)id; return EX_OK; }
static int eject_switch(const char *arg) { ejected = arg; return EX_OK; }
static void usage_switch(void) { usages++; }
""" + id_parsers + r"""
""" + (id_switch.replace("return show_descriptors", "return desc_switch")
         .replace("return eject(", "return eject_switch(")
         .replace("usage();", "usage_switch();")) + r"""

/* each row: the arguments, the switch's place, the id /D reads or -1 where refused, and for
   /E the argument stopped or NULL where refused */
static int id_checks(void)
{
    static struct { const char *a[4]; int argc, i; long id; const char *stop; } t[] = {
        { { "r", "/E", "3" }, 3, 1, -1, "3" },
        { { "r", "-e", "65535" }, 3, 1, -1, "65535" },
        { { "r", "/E", "E:" }, 3, 1, -1, "E:" },
        { { "r", "/E", "3oops" }, 3, 1, -1, NULL },
        { { "r", "/E", "65536" }, 3, 1, -1, NULL },
        { { "r", "/E", "65539" }, 3, 1, -1, NULL },
        { { "r", "/E", "4294967299" }, 3, 1, -1, NULL },
        { { "r", "/E", "-3" }, 3, 1, -1, NULL },
        { { "r", "/E", "0x3" }, 3, 1, -1, NULL },
        { { "r", "/E", "" }, 3, 1, -1, NULL },
        { { "r", "/E", "E" }, 3, 1, -1, NULL },
        { { "r", "/E", "E:\\" }, 3, 1, -1, NULL },
        { { "r", "/E" }, 2, 1, -1, NULL },
        { { "r", "/E", "3", "4" }, 4, 1, -1, NULL },
        { { "r", "x", "/E", "3" }, 4, 2, -1, NULL },
        { { "r", "/E3", "5" }, 3, 1, -1, NULL },
        { { "r", "/D", "3" }, 3, 1, 3, NULL },
        { { "r", "/D", "0" }, 3, 1, 0, NULL },
        { { "r", "/D", "3oops" }, 3, 1, -1, NULL },
        { { "r", "/D", "65539" }, 3, 1, -1, NULL },
        { { "r", "/D" }, 2, 1, -1, NULL },
    };
    unsigned k;
    int failures = 0, r, refused;
    for (k = 0; k < sizeof(t) / sizeof(t[0]); k++) {
        desc_id = -1;
        ejected = NULL;
        usages = 0;
        r = id_switch(t[k].argc, (char **)t[k].a, t[k].i);
        refused = t[k].id < 0 && !t[k].stop;
        if (desc_id != t[k].id || (t[k].stop ? !ejected || strcmp(ejected, t[k].stop) : ejected != NULL) ||
            r != (refused ? EX_USAGE : EX_OK) || usages != (unsigned)refused) {
            printf("FAIL device id arguments, row %u\n", k);
            failures++;
        }
    }
    return failures;
}

#define __interrupt
#define _A_NORMAL 0
#define _A_SUBDIR 0x10
#define _A_VOLID 0x08
#define _A_RDONLY 0x01
union REGS {
    struct { unsigned ah; } h;
    struct { unsigned ax, bx, cx, dx, cflag; } x;
};
typedef void (*vector_t)(void);
typedef int (*critical_t)(unsigned, unsigned, unsigned *);
static void orig_break(void) {}
static void orig_error(void) {}
static vector_t vectors[256];
static critical_t critical_handler;
static unsigned critical_flags;
static unsigned resume_action, resumes, returns, fault_on, apparent_success;
static unsigned rename_fault, remove_fault;
static unsigned creates, closes, writes, deletes, renames, probes;
static FILE *camera_out;
static void use_stdout(void) { camera_out = stdout; }
static unsigned flush_fault, flushes, flush_unprotected, temp_removed;
static unsigned watch_output, diagnostics, output_unprotected;
static unsigned char pb[RDCU_PB_STATE + 1];
static int flush_result;
static char candidate[FILENAME_MAX];

void _hardresume(unsigned action) { resume_action = action; resumes++; }
void _hardretn(unsigned action) { (void)action; returns++; }
static void installed_error(void) { critical_handler(critical_flags << 8, 0, NULL); }

static void critical_fault(unsigned flags)
{
    /* Restoring INT 24h routes later faults away from the tool's handler. */
    critical_flags = flags;
    vectors[0x24]();
}

static void _harderr(critical_t handler)
{
    critical_handler = handler;
    vectors[0x24] = installed_error;
}
static vector_t _dos_getvect(unsigned n) { return vectors[n]; }
static void _dos_setvect(unsigned n, vector_t handler) { vectors[n] = handler; }
static void int86(unsigned n, union REGS *in, union REGS *out)
{
    (void)n;
    (void)in;
    out->x.cflag = 0;
}
static unsigned _dos_creatnew(const char *path, unsigned attr, int *handle)
{
    (void)attr;
    if (creates == 1 && fault_on == 2 && !strcmp(path, "RDCU0000.TMP")) return 80;
    *handle = ++creates;
    if (creates != fault_on) return 0;
    strcpy(candidate, path);
    critical_fault(apparent_success ? CT_CRIT_IGNORE_OK : CT_CRIT_FAIL_OK);
    return apparent_success ? 0 : 5;
}
static unsigned _dos_close(int handle) { (void)handle; closes++; return 0; }
static unsigned _dos_write(int handle, const void *buf, unsigned len, unsigned *used)
{
    (void)handle;
    (void)buf;
    writes++;
    *used = len;
    return 0;
}
static unsigned _dos_getfileattr(const char *path, unsigned *attr)
{
    *attr = 0;
    if (strcmp(path, candidate) == 0) {
        probes++;
        return 5;
    }
    return strcmp(path, "PHOTO.JPG") == 0 ? 0 : 2;
}
static int stub_rename(const char *from, const char *to)
{
    (void)from;
    (void)to;
    renames++;
    if (rename_fault) critical_fault(CT_CRIT_IGNORE_OK);
    return 0;
}
static int stub_remove(const char *path)
{
    if (!strcmp(path, "RDCU0000.TMP")) temp_removed = 1;
    deletes++;
    if (remove_fault) critical_fault(CT_CRIT_IGNORE_OK);
    return 0;
}
static int camera_printf(const char *format, ...)
{
    int result;
    va_list args;
    if (watch_output) {
        diagnostics++;
        if (flushes || vectors[0x23] == orig_break || vectors[0x24] == orig_error ||
            (frame_gone && !temp_removed)) output_unprotected = 1;
    }
    va_start(args, format);
    result = vfprintf(camera_out, format, args);
    va_end(args);
    return result;
}

static int stub_flush(FILE *out);
#undef stdout
#define stdout camera_out
#define fflush(out) stub_flush(out)
#define rename(from, to) stub_rename(from, to)
#define remove(path) stub_remove(path)
#define printf camera_printf
""" + failed + "\n" + usage + "\n" + camera_adapter + r"""
#undef printf
#undef rename
#undef remove
#undef fflush
#undef stdout

static int stub_flush(FILE *out)
{
    flushes++;
    if (vectors[0x23] != cam_break || vectors[0x24] != installed_error ||
        critical_handler != cam_critical)
        flush_unprotected = 1;
    flush_result = fflush(out);
    if (flush_fault) critical_fault(CT_CRIT_IGNORE_OK);
    return flush_result;
}

static int listing_checks(void)
{
    int failures = 0, r;
    memset((void *)&cam_crit, 0, sizeof(cam_crit));
    /* A listing write to the read-only stream is short, but its flush succeeds. */
    camera_out = fopen("infotest.c", "r");
    if (!camera_out) {
        puts("FAIL open listing stream");
        return 1;
    }
    r = cameras(0, NULL);
    if (!ferror(camera_out) || flush_result || cam_crit.failed || r != EX_NODEV) {
        puts("FAIL short listing write");
        failures++;
    }
    fclose(camera_out);

    use_stdout();
    resumes = 0;
    flush_fault = 1;
    r = cameras(0, NULL);
    flush_fault = 0;
    if (flush_result || !cam_crit.failed || resumes != 1 || r != EX_NODEV) {
        puts("FAIL critical error on listing flush");
        failures++;
    }
    return failures;
}

static int camera_checks(void)
{
    char *args[] = { "0", "PHOTO.JPG" };
    int failures = 0;
    unsigned backup, critical = 0, i;
    unsigned long used;
    const unsigned once[] = { RDCU_FN_CAM_FRAME, RDCU_FN_CAM_STOP };
    for (i = 0; i < sizeof(once) / sizeof(once[0]); i++) {
        busy_fn = once[i];
        waits = 0;
        if (cam_call(NULL, once[i], 0, 0, big, BIGSZ, &used) != RDCU_E_BUSY || waits) {
            printf("FAIL busy %s retried by adapter\n", i ? "stop" : "frame");
            failures++;
        }
    }
    for (fault_on = 1; fault_on <= 2; fault_on++) {
        backup = fault_on == 2;
        for (apparent_success = 0; apparent_success <= 1; apparent_success++) {
            creates = closes = writes = deletes = renames = stops = probes = 0;
            resumes = returns = 0;
            candidate[0] = 0;
            memset((void *)&cam_crit, 0, sizeof(cam_crit));
            vectors[0x23] = orig_break;
            vectors[0x24] = orig_error;
            if (cameras(2, args) != EX_NODEV || creates != fault_on ||
                writes != 2 * backup || closes != backup || stops != 1 ||
                deletes != backup || renames || probes != 1) {
                printf("FAIL uncertain create %u/%u\n", fault_on, apparent_success);
                failures++;
            }
            if (resumes != 1 || returns ||
                resume_action != (apparent_success ? CT_CRIT_IGNORE : CT_CRIT_FAIL)) {
                puts("FAIL INT 24h action");
                failures++;
            }
            if (vectors[0x23] != orig_break) {
                puts("FAIL INT 23h restore");
                failures++;
            }
            if (vectors[0x24] != orig_error) {
                puts("FAIL INT 24h restore");
                failures++;
            }
        }
    }
    /* DOS can report success after an ignored error in either operation. */
    _harderr(cam_critical);
    rename_fault = remove_fault = 1;
    cam_crit.occurred = 0;
    if (cam_rename(NULL, "RDCU0000.TMP", "PHOTO.JPG") != CT_UNCERTAIN ||
        resume_action != CT_CRIT_IGNORE) {
        puts("FAIL uncertain rename");
        failures++;
    }
    cam_crit.occurred = 0;
    if (cam_remove(NULL, "RDCU0000.TMP", &critical) || !critical ||
        resume_action != CT_CRIT_IGNORE) {
        puts("FAIL uncertain deletion");
        failures++;
    }
    _dos_setvect(0x24, orig_error);
    return failures;
}

static int diagnostic_checks(void)
{
    char *args[] = { "0", "PHOTO.JPG" };
    int failures = 0, r;
    memset((void *)&cam_crit, 0, sizeof(cam_crit));
    fault_on = creates = closes = writes = deletes = renames = stops = 0;
    candidate[0] = 0;
    temp_removed = flushes = diagnostics = output_unprotected = 0;
    watch_output = frame_gone = 1;
    r = cameras(2, args);
    frame_gone = 0;
    if (r != EX_NODEV || creates != 1 || writes != 1 || closes != 1 ||
        stops != 1 || deletes != 1 || !temp_removed || renames ||
        diagnostics != 1 || output_unprotected || flushes != 1 ||
        vectors[0x23] != orig_break || vectors[0x24] != orig_error) {
        puts("FAIL unprotected mid-frame driver diagnostic");
        failures++;
    }

    flushes = diagnostics = output_unprotected = 0;
    r = cameras(1, args);
    watch_output = 0;
    if (r != EX_USAGE || diagnostics != 1 || output_unprotected || flushes != 1 ||
        vectors[0x23] != orig_break || vectors[0x24] != orig_error) {
        puts("FAIL unprotected camera usage");
        failures++;
    }
    return failures;
}

int main(int argc, char **argv)
{
    char *args[] = { "rdcutrdo", "/C", "0", "PHOTO.JPG" };
    unsigned i;
    int failures = 0;
    const char *switches[] = { "/C", "-C", "/c", "-c", "/CAT", "-cat" };

    if (argc == 3)
        return tree_output(argv[1][0], argv[1][1] == '2', argv[2][0] == 'e');
    device[0] = sizeof(device);
    device[1] = 1;
    config[0] = 9;
    config[1] = 2;
    config[2] = sizeof(config) & 0xFF;
    config[3] = sizeof(config) >> 8;
    for (i = 9; i + 4 <= sizeof(config); i += 4) {
        config[i] = 4;
        config[i + 1] = 0xFE;
    }
    config[i] = sizeof(config) - i;
    config[i + 1] = 0xFD;
    if (show_descriptors(7) != EX_OK || req.retlen != sizeof(config) + 24) {
        puts("FAIL 25 KB configuration and framing fit");
        failures++;
    }
    for (i = 0; i < sizeof(switches) / sizeof(switches[0]); i++) {
        args[1] = (char *)switches[i];
        if (dispatch(4, args) != (i < 4)) {
            printf("FAIL camera switch %s\n", args[1]);
            failures++;
        }
    }
    use_stdout();
    failures += camera_checks();
    failures += listing_checks();
    failures += diagnostic_checks();
    failures += id_checks();
    if (flush_unprotected) {
        puts("FAIL unprotected camera flush");
        failures++;
    }
    printf("infotest: 53 host checks, %d failures\n", failures);
    return failures != 0;
}
"""


def keeps_bios_break(source):
    # DOS termination bypasses the cleanup in cameras(). Guard the ownership
    # rule independently of the normal return path.
    return not re.search(r"_dos_setvect\s*\(\s*0x1b\b", source, re.I)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--src", type=Path, required=True)
    parser.add_argument("--driver", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("cmd", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    cmd = args.cmd[1:] if args.cmd and args.cmd[0] == "--" else args.cmd
    if not cmd:
        parser.error("a compile command is required")
    source = args.src.read_text(encoding="ascii")
    driver = args.driver.read_text(encoding="ascii")
    calls = args.src.with_name("rdcucall.c").read_text(encoding="ascii")
    install = "_dos_setvect(0x23, cam_break);"
    assert source.count(install) == 1
    old_vector = source.replace(install, install + "\n    _dos_setvect(0x1B, cam_break);")
    bios_ok = keeps_bios_break(source) and not keeps_bios_break(old_vector)
    print(f"infotest: 1 vector ownership check, {int(not bios_ok)} failures, "
          "1 altered vector check")
    def alter(before, after):
        assert source.count(before) == 1, before
        return source.replace(before, after)

    flush = extract(r"^    if \(\(fflush\(stdout\).*?$", source)
    restore = "    _dos_setvect(0x24, old_critical);"
    early_status = "    if (r > RDCU_E_OK) result = failed(r);"
    late_status = "    return result == EX_NODEV && r > RDCU_E_OK ? failed(r) : result;"
    restore_break = "    _dos_setvect(0x23, old_ctrlc);"
    restored_return = f"{restore_break}\n    return result;"
    marker = b"Descriptor of type 0xFD"
    paths = [f"Could not confirm removal of camera file: RDCU{i:04X}.TMP".encode("ascii")
             for i in range(2)]
    variants = (
        ("original", source, b""),
        ("short-reply", alter("id, 0, 0, big, BIGSZ", "id, 0, 0, big, 24576U"),
         b"FAIL 25 KB configuration and framing fit"),
        ("short-trees", alter("#define BIGSZ 32768U", "#define BIGSZ 24576U"), b""),
        ("clipped-decode", alter("total = MIN(req.retlen, (unsigned long)BIGSZ);",
                                 "total = MIN(req.retlen, 24576UL);"), b""),
        ("critical-ignored-on-create", alter("if (cam_crit.occurred) return CT_UNCERTAIN;",
                                            "if (0) return CT_UNCERTAIN;"), b"FAIL uncertain create 1/0"),
        ("critical-ignored-on-rename", alter("return cam_crit.occurred ? CT_UNCERTAIN",
                                            "return 0 ? CT_UNCERTAIN"), b"FAIL uncertain rename"),
        ("critical-ignored-on-delete", alter("*critical = cam_crit.occurred;",
                                            "*critical = 0;"), b"FAIL uncertain deletion"),
        ("hardretn", alter("_hardresume(reply);", "_hardretn(reply);"), b"FAIL INT 24h action"),
        ("wrong-action", alter("_hardresume(reply);", "_hardresume(0);"), b"FAIL INT 24h action"),
        ("restore-break", alter("_dos_setvect(0x23, old_ctrlc);", "(void)old_ctrlc;"),
         b"FAIL INT 23h restore"),
        ("restore-critical", alter("_dos_setvect(0x24, old_critical);", "(void)old_critical;"),
         b"FAIL INT 24h restore"),
        ("listing-stream-error-ignored", alter(" || ferror(stdout)", ""),
         b"FAIL short listing write"),
        ("listing-flush-critical-ignored", alter(" || cam_crit.failed) && result", ") && result"),
         b"FAIL critical error on listing flush"),
        ("listing-flush-after-restore", alter(f"{flush}\n\n{restore}", f"{restore}\n{flush}"),
         b"FAIL critical error on listing flush"),
        ("flush-after-break-restore", alter(f"{flush}\n\n{restore}\n{restore_break}",
                                           f"{restore_break}\n{flush}\n\n{restore}"),
         b"FAIL unprotected camera flush"),
        ("usage-without-flush", alter("            goto flush;", "            goto restore;")
         .replace("\nflush:\n", "\n").replace(restore, f"restore:\n{restore}"),
         b"FAIL unprotected camera usage"),
        ("late-driver-diagnostic", alter(early_status + "\n", "").replace(
            restored_return, restored_return.replace("    return result;", late_status)),
         b"FAIL unprotected mid-frame driver diagnostic"),
        ("frame-retry", alter("fn == RDCU_FN_CAM_FRAME || fn == RDCU_FN_CAM_STOP",
                              "fn == RDCU_FN_CAM_STOP"), b"FAIL busy frame retried by adapter"),
        ("stop-retry", alter("fn == RDCU_FN_CAM_FRAME || fn == RDCU_FN_CAM_STOP",
                             "fn == RDCU_FN_CAM_FRAME"), b"FAIL busy stop retried by adapter"),
        ("id-reads-as-far-as-it-goes", alter("if (*s < '0' || *s > '9') return 0;",
                                             "if (*s < '0' || *s > '9') break;"),
         b"FAIL device id arguments, row 3"),
        ("id-narrowed", alter("if (n > 0xFFFFUL) return 0;", "n &= 0xFFFFUL;"),
         b"FAIL device id arguments, row 4"),
        ("stop-with-more-arguments", alter("argc != 3 ||", "argc < 3 ||"),
         b"FAIL device id arguments, row 13"),
        ("stop-with-a-joined-argument", alter("a[2] || argc != 3", "argc != 3"),
         b"FAIL device id arguments, row 15"),
        ("long-switch", source.replace("if (!a[2]) return cameras", "return cameras"),
         b"FAIL camera switch /CAT"),
    )
    small_reply = int(extract(r"^#define RDCU_E_SMALL\s+\d+", (
        args.src.parent.parent / "include" / "rdcuapi.h").read_text(encoding="ascii")).split()[-1])
    failures = int(not bios_ok)
    for name, variant, expected in variants:
        work = (args.work / name).resolve()
        work.mkdir(parents=True, exist_ok=True)
        test = work / "infotest.c"
        exe = work / "infotest.exe"
        test.write_bytes(host_program(variant, driver, calls).replace("\n", "\r\n").encode("ascii"))
        command = [part.replace("{inc}", str(work)).replace("{src}", str(test))
                   .replace("{exe}", str(exe)) for part in cmd]
        subprocess.run(command, cwd=work, check=True)
        if name in ("original", "short-trees"):
            for view in ("b1", "b2", "t1", "t2"):
                actual = subprocess.run([str(exe), view, "actual"], cwd=work, stdout=subprocess.PIPE)
                expected_output = subprocess.run([str(exe), view, "expected"], cwd=work,
                                                 check=True, stdout=subprocess.PIPE).stdout
                ok = (actual.returncode == 0 and actual.stdout == expected_output
                      if name == "original" else actual.returncode == small_reply and not actual.stdout)
                if not ok:
                    print(f"{name}: {view} returned {actual.returncode}, "
                          f"{len(actual.stdout)} bytes vs {len(expected_output)} expected")
                    failures += 1
            check = "whole tree output" if name == "original" else "short-buffer refusal"
            print(f"{name}: 4 {check} checks")
        if name == "short-trees":
            continue
        result = subprocess.run([str(exe)], cwd=work, check=False, stdout=subprocess.PIPE)
        lines = result.stdout.splitlines()
        if name == "original" and (result.stdout.count(marker) != 1 or any(lines.count(path) != 2 for path in paths)):
            print("original: missing descriptor marker or uncertain path")
            failures += 1
        if name in ("original", "late-driver-diagnostic") and lines.count(b"No such device.") != 1:
            print(f"{name}: missing mid-frame driver diagnostic")
            failures += 1
        if name == "clipped-decode":
            if marker in result.stdout:
                print("clipped-decode: unexpectedly printed the descriptor marker")
                failures += 1
            else:
                print("clipped-decode: rejected because the descriptor marker is missing")
        for line in lines:
            if line.startswith((b"FAIL ", b"infotest:")):
                print(f"{name}: {line.decode('ascii')}")
        if result.returncode != bool(expected) or (expected and expected not in lines):
            print(f"{name}: unexpected result")
            failures += 1
    print(f"infotest: {len(variants) - 1} altered builds, {failures} unexpected results "
          "(including the BIOS vector check)")
    return int(bool(failures))


if __name__ == "__main__":
    raise SystemExit(main())
