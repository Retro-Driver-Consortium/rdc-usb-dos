#!/usr/bin/env python3
"""instalter.py - altered copies of the installer that tests/installer/insttest.c must fail.

Written new in rdc-usb-dos; test code. The WIN.INI alterations undo rules for
removing empty keys and sections during uninstall (design record 0009,
section 4.11). The AUTOEXEC.BAT alterations undo rules for RDCUWAPI.COM's
line (design record 0007, section 15): written after
the leading ECHO, REM and empty lines, a line already there given the installation
folder's program with what is before and after its word kept, a line naming that
file left alone, every line that runs it taken out by the uninstaller, and a text,
a folder or a line with no room refused with nothing changed. The copy is written
into a folder of its own, insttest.c is built with it and run on the fixtures, and
it must reach and fail the alteration's expected assertion. A test that passes an altered copy proves nothing about that rule.
The Setup refusal alterations cover both kinds of boot files and the entry point.
Each alteration's text must occur exactly once in the file, so that an edit of the
file that moves the text stops this script rather than leaving the alteration a
no-op. The DOS-handoff check drives the guest runner with a simulated console
and tries a copy that sends restart before DOS is ready.

    python instalter.py --src FILE --fixtures DIR --work DIR
        [--map FILE] [--full] [--jobs N] -- <the compile command>

--src is src/installer/rdcuedit.c. In the compile command, {src} stands for the
altered copy and {exe} for the program to build; the command is run with the
environment as given, in the copy's folder, one copy after another; then each
{exe} FIXTURES RUNDIR is run, RUNDIR a folder of the copy's own, up to --jobs of
them at once (default 1). An altered copy may leave code unreachable, so the
command should not make warnings errors.

By default the unaltered program records which sections make each check.
--map FILE must come from a completed whole run of the same unaltered
test on the same fixtures. The trailer confirms only that the file is
complete. The caller must ensure the map is current and keep it outside
WORK/base. A copy runs the sections that make its expected check, provided
those sections pass alone in the unaltered program. All other copies run
the whole program.
--full or DOSJ_ALTER_FULL=1 runs every copy over the whole program and
skips map generation and the clean section runs.
"""
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

# insttest's own limit for its run folder (RUNDIR_MAX): the installer's path buffers are short
RUNDIR_MAX = 99
PROGRAM_TIMEOUT = 900
COPY_TIMEOUT = 1200

ALTERATIONS = [
    ("the uninstaller's count leaves out the manual",
     'n += un_going(dir, un_manual(i, page));',
     'n += 0;',
     "count: no log, no settings file: the count said before"),
    ("a settings file that goes back to its original is counted as deleted",
     '&& ini_record_matches(note, path) && !f_state(bak);',
     '&& ini_record_matches(note, path);',
     "count: a settings file that gets its original back stays: the count said before"),
    ("a log made by the run is counted after it",
     'bad |= un_file_remove(dir, STLOG, log_new ? &made : &n);',
     'bad |= un_file_remove(dir, STLOG, &n);',
     "count: no log, no settings file: the count after it"),
    ("a deleted settings file is not counted after the removal",
     'if (had && !comm_file_state(path))',
     'if (0)',
     "count: Setup's own settings file is deleted: the count after it"),
    ("a text takes room for the most lines a file may have at once",
     "int cap = (need + 63) & ~63;",
     "int cap = MAXL;",
     "memory: a small text takes room for its own lines only"),
    ("the new room of a text is filled, not zeroed",
     "memset(t->eol + t->cap, 0, cap - t->cap);",
     "memset(t->eol + t->cap, 1, cap - t->cap);",
     "memory: a line set in place ends as a new text's does"),
    ("the driver put behind WINAUDIO.SYS",
     'for (k = a + 1; k < n && !winaudio_ends(t, seq, k, n); k++)',
     'for (k = a + 1; k < n; k++)',
     "CONFIG.SYS beside WINAUDIO: directly before WINAUDIO.SYS"),
    ('a configuration without the driver not counted',
     's.bad |= served < cfg_names(x, names);',
     's.bad |= served < 0;',
     "enhanced mode step: a choice with no line of the driver leaves Windows without it"),
    ("another program's WINSOUND.DRV replaced",
     'if (names_file(cur, "WINSOUND.DRV")) {',
     'if (0) {',
     "/STD beside another sound program: WINSOUND.DRV and WINBEEP.DRV are kept"),
    ("a line's first selector taken",
     "        one = p[2] == '1' ? 1 : 2;",
     "        if (one == 4) one = p[2] == '1' ? 1 : 2;",
     "enhanced mode step: the lines' images, the text not changed"),
    ('a blank line left before the group request',
     ' && stricmp(sec, GRPSEC))',
     ')',
     "WIN.INI with no run=: the request and RDCUGRP in run="),
    ("the core image of a named driver is deleted",
     '(!stricmp(file, "RDCUCORE.BIN") && un_ref("RDCUDOS.SYS"))',
     '0',
     "the review's findings: the core image of a driver still named is kept"),
    ("the platform's files deleted beside a driver another product loads",
     '((!stricmp(file, "PLATCORE.BIN") || !stricmp(file, "PLAT.386")) && un_ref("PLATDRV.SYS"))',
     '0',
     "uninstall: the platform's three files stay where a line still names its driver"),
    ("an old CD line's switches are dropped on FreeDOS",
     '        strcpy(opts, cd_carry);',
     '        ;',
     "FreeDOS: the CD line keeps the switches of CONFIG.SYS's"),
    ("a numbered CD line gets a second one",
     '    for (i = 0; cfg_fdos && i < w->n; i++)',
     '    for (i = 0; 0 && i < w->n; i++)',
     "FreeDOS: a numbered CD line gets no second one"),
    ("the last LASTDRIVE line decides on FreeDOS",
     '        if (!cfg_fdos || !c || d < c)',
     '        if (1)',
     "FreeDOS: the smallest LASTDRIVE of the menu counts"),
    ("a numbered driver line in FreeDOS's file is not looked for",
     '        if (menu_loads(t->l[i], SYSFILE)) {',
     '        if (0) {',
     "FreeDOS: a numbered line of the driver is left, and nothing is written"),
    ("FreeDOS's line goes before later DEVICE lines",
     '        if (dev_line(p, NULL, NULL, NULL) && !dev_line(p, CDSYS, NULL, NULL))',
     '        if (0)',
     "FreeDOS: the line goes after the later DEVICE? line"),
    ("numbered XMS lines of FreeDOS are not read",
     '        if (is_xms(p))\r\n            x = 1;',
     '        if (is_xms(t->l[i]))\r\n            x = 1;',
     "FreeDOS: a stock menu file takes the line"),
    ("!LASTDRIVE is not read as a LASTDRIVE line",
     "        p = cfg_prefix(t->l[i]);        /* FreeDOS's !LASTDRIVE */",
     '        p = t->l[i];',
     "FreeDOS: !LASTDRIVE is a LASTDRIVE line"),
    # the state's stage, the group file record and the probe's references (record 0048, 10.1)
    ("the state's stage made before its note",
     '    if (f_state(tmp) || stage_note(jn, "SSG", &note, 1, 3)) {',
     '    if (f_state(tmp)) {',
     "a reset at creation 2: recovered before the journal: the stage settled by its note, the state whole"),
    ("the state's note not settled by recovery",
     '    return note_recover(jn, "STG", ok) || note_recover(jn, "SSG", ok) ||\r\n',
     '    return note_recover(jn, "STG", ok) ||\r\n',
     "a reset at creation 2: the next save after a reset before the journal is not refused"),
    ("the state's note left after the save",
     '    /* a stage the journal keeps for the next run keeps its note too */\r\n    if (st_note_gone(jn, tmp))\r\n        bad = 1;',
     '',
     "a reset at creation 2: recovered before the journal: the stage settled by its note, the state whole"),
    ("a group file deleted that another installation names",
     '    if (k > 0) {',
     '    if (0) {',
     "group file record: a group file that another installation names is kept, the record a done mark"),
    ("Setup deletes a group file that another installation names",
     '        if (k || comm_delete(file))',
     '        if (comm_delete(file))',
     "group file record: Setup keeps a group file that another installation names, with its record, and asks for no group"),
    ("a group file that an unreadable installation may name marked done",
     '    if (k > 0) {',
     '    if (k) {',
     "group file record: a group file that an unreadable installation may name keeps its record too"),
    ("a group file from the drive's root taken with no drive",
     "        int drive = !SLASH(val[1]) && win[0] && win[1] == ':';",
     '        int drive = 0;',
     "group file record: a group file named from the drive's root is on Windows' drive"),
    ("a group file the state cannot name stops the removal",
     "    if (!st_path_ok(file) || strchr(file, ' '))\r\n        return 0;",
     '    if (0)\r\n        return 0;',
     "group file record: a group file the state cannot name gets no record, and stops nothing"),
    ("the removal's own edit not recorded",
     '            if (un[k].ours && !st_written(un[k].path, un[k].size, un[k].crc))',
     '            if (0)',
     "originals: the second gives the original back whole"),
    ("a changed file recorded as the removal's own",
     '        un[k].ours = (char)(!same && st_ours(path));',
     '        un[k].ours = (char)(!same && st_cur);',
     "originals: a file changed since Setup keeps the original beside it"),
    ("the communications note settled as an interrupted run's",
     '        f_aside(stage, jn, "STG");\r\n        if (f_gone(stage))',
     '        if (un_recover(jn, ok))',
     "Communications helper: a run that ends well settles its own note without a word of recovery"),
    ("an entry that names another cleaned installation's group file left",
     '        for (n = 0; n < pm_nfiles && !(',
     '        for (n = 0; n < 1 && !(',
     "the program group: an entry that names another cleaned installation's group file goes too"),
    ("the user's empty load= removed",
     '    for (i = load ? 0 : 1; i < 2; i++) {',
     '    for (i = 0; i < 2; i++) {',
     "a load= the user added: the original keys and user edits kept"),
    ("a group file that a later run's installation names marked done",
     '        return k == GRP_LATER ? 1 : grp_unrecord(jn, win, 1);',
     '        return grp_unrecord(jn, win, 1);',
     "group file record: a group file that a later run's installation names keeps its record for that run"),
    ("a move's installations forgotten",
     '        if (st_add_win(s, from->win[i]) < 0)',
     '        if (0)',
     "preflight: a move to another folder takes the recorded installations and keys along"),
    ("a move's records over newer ones",
     '            take |= f_match(e->key, size, crc);',
     '            take = 1;',
     "preflight: of two records of a file's written bytes the one it matches stays"),
    ("an original that the other state took not taken for Setup's own",
     '            take |= !strcmp(e->val, "taken");',
     '            ;',
     "preflight: two states of one installation joined, and too many refused"),
    ("a full list stops the other state's keys",
     '        if (st_add_win(s, from->win[i]) < 0)\r\n            bad = -1;',
     '        if (st_add_win(s, from->win[i]) < 0)\r\n            return -1;',
     "preflight: two states of one installation joined, and too many refused"),
    ("the package's mouse description left with another driver",
     '    } else if (ini_find(t, "boot.description", "mouse.drv", desc) >= 0 && !stricmp(desc, MOUSEDESC)) {',
     '    } else if (0) {',
     "key by key: another mouse driver chosen since: the package's description goes"),
    ("a full table refuses a new record",
     '        if (s->n == ST_MAXE && st_room(s))',
     '        if (s->n == ST_MAXE)',
     "preflight: a full table gives up the records of a Windows cleaned since, never a listed one's"),
    ("a full table gives up a listed Windows' records",
     '        if (st_win(s, dir) < 0)\r\n            return !st_unset',
     '        if (1)\r\n            return !st_unset',
     "preflight: a full table gives up the records of a Windows cleaned since, never a listed one's"),
    ("a Windows driver that a startup file names not kept",
     '                if (!stricmp(un_names[k], win_drvs[i]))',
     '                if (0)',
     "Windows communications driver: a startup file that names a Windows driver keeps it"),
    ("another installation's IOS.INI not read",
     '    if (!r)\r\n        un_scan(t);\r\n    t_free(t);\r\n    if (r < 0)\r\n        bad = -1;',
     '    t_free(t);\r\n    if (r < 0)\r\n        bad = -1;',
     "batch: another installation's IOS.INI keeps what it names, Setup's own line nothing"),
    ("Setup's own values taken as references of the installation of /W:",
     '                if (ini_find(t, win_vals[k][0], win_vals[k][1], val) < 0 || stricmp(val, win_vals[k][2]))',
     '                if (1)',
     "batch: the installation of /W: keeps the driver a line of the user's names, not Setup's"),
    ("/SHOW does not read the recorded installations' references",
     '        show_refs(s->win[i]);',
     '        ;',
     "/SHOW: a driver that another recorded installation names is retained"),
    ("/SHOW takes one that cannot be edited as naming nothing",
     '        un_refs_all();\r\n        show_starts = 1;',
     '        ;',
     "/SHOW: a driver that one which cannot be edited may name is retained"),
    ("the package's lines in FreeDOS's own files kept as references",
     '        named |= un_ref_startup(path);\r\n    }',
     '        named |= un_ref_startup(path);\r\n        if (i > 1)\r\n            un_ref_file(path);\r\n    }',
     "Windows communications driver: FreeDOS's own files are edited too: a line of theirs keeps nothing before the edit"),
    ("the selector lost on FreeDOS",
     'cfg_line(line, dir, base, sel[0]) ? CFG_NOROOM',
     'cfg_line(line, dir, base, "") ? CFG_NOROOM',
     "FreeDOS: a second run keeps the line's selector"),
    ("the unread CONFIG.SYS's selector lost on FreeDOS",
     'strcpy(sel[0], old ? "" : vxd_carry);',
     'strcpy(sel[0], "");',
     "FreeDOS: the selector of CONFIG.SYS's line goes on"),
    ("a name after a variable's end not seen",
     " && q[-1] != '%'))",
     '))',
     'Windows communications driver: a helper started through a variable is seen'),
    ("a startup file that starts the helper not seen",
     '    r = r < 0 || (!r && comm_wide(t));',
     '    r = r < 0;',
     'Windows communications driver: a startup file that starts the helper is seen'),
    ("a move's keys forgotten",
     '    for (i = 0; i < from->n; i++) {',
     '    for (i = 0; i < 0; i++) {',
     "preflight: a move to another folder takes the recorded installations and keys along"),
    ("a group file that cannot be deleted marked done",
     '        warn("cannot delete %s", file);\r\n        un_left = 1;\r\n        return 1;\r\n    }',
     '        warn("cannot delete %s", file);\r\n        un_left = 1;\r\n        return grp_unrecord(jn, win, 1) ? -1 : 1;\r\n    }',
     "group file record: a group file that cannot be deleted keeps its record, never a done mark"),
    ("a group file that cannot be deleted lets the state go",
     '        warn("cannot delete %s", file);\r\n        un_left = 1;',
     '        warn("cannot delete %s", file);',
     "group file record: a group file that cannot be deleted keeps its record, never a done mark"),
    ("a group file record made in a state kept in memory only",
     '    if (!st_cur || !st_curpath[0])\r\n        return 0;\r\n    /* a name with no',
     '    if (!st_cur)\r\n        return 0;\r\n    /* a name with no',
     "group file record: a state kept in memory only gets no group file record"),
    ("a PROGMAN.INI that needs no edit stops the cleaning",
     '            if (i < 2)\r\n                whole = 0;',
     '            whole = 0;\r\n            if (i < 2)\r\n                whole = 0;',
     "probe: a PROGMAN.INI that needs no edit stops nothing"),
    ("a PROGMAN.INI whose group cannot be edited taken for cleaning",
     '    if (tail && group > 0)',
     '    if (0)',
     "probe: one with the package's group that cannot be edited does"),
    ("a record too long to be deleted taken as whole",
     '    if (p && strlen(p) < VMAX && ((*p',
     '    if (p && ((*p',
     "probe: a record too long to be Setup's is nothing to clean"),
    ("a file that cannot be edited not read once another has something left",
     '    for (i = 0; i < 3 && left >= 0; i++) {',
     '    for (i = 0; i < 3 && !left; i++) {',
     "probe: nor where another file has something to clean"),
    ("a group file named by another path of DOS's left",
     '    return comm_fullpath && !comm_fullpath(named, a)',
     '    return 0 && !comm_fullpath(named, a)',
     "the program group: every key that names the same group file goes, another folder's stays"),
    ("one communications file retained without the other",
     '    if (h)\r\n        win_keep(COMMHELP);',
     '',
     "probe: a line naming one communications file retains the pair"),
    ("the pair that another installation keeps taken as deletable",
     '        !(ed_comm_kept && ed_comm_kept(win));',
     '        1;',
     "probe: another installation that keeps the pair retains it"),
    ("WIN.INI's lines not looked at after the edit",
     '    if (r == 0 && fn == win_remove && arg && ed_win_lines)',
     '    if (0)',
     "batch: WIN.INI's lines looked at after the edit, and Setup's empty key out"),
    ("a PROGMAN.INI that cannot be read passed over",
     '    for (i = 0; i < 3; i++)\r\n        if (!path_join(path, win, ini[i]) || un_ref_file(path))',
     '    for (i = 0; i < 2; i++)\r\n        if (!path_join(path, win, ini[i]) || un_ref_file(path))',
     "batch: a PROGMAN.INI that cannot be read: every file is kept"),
    ("a group file that cannot be read taken as changed",
     '    if (r < 0 || (r && f_print(file, &now, &sum)))\r\n        return -1;',
     '    if (r < 0 || (r && f_print(file, &now, &sum)))\r\n        r = 0;',
     "group file record: a group file that cannot be read keeps its record, and Setup asks for no group"),
    ("the communications pair not looked for in PROGMAN.INI",
     '    for (i = 0; i < 4 && !named; i++) {',
     '    for (i = 0; i < 2 && !named; i++) {',
     "batch: another installation's PROGMAN.INI names a communications file by its path"),
    ("a line of the package's own section taken as a reference",
     '        if (!own && i == 1) {',
     '        if (0) {',
     "batch: a line of the package's own section counts only where it stays"),
    ("the saved values of [RdcUsb] passed over",
     '        if (!own && i == 1) {',
     '        if (!own && i == 0)\r\n            ini_del_sec(t, OWNSEC);\r\n        if (!own && i == 1) {',
     "batch: SYSTEM.INI's sections count all, for a cleanup puts the saved values back"),
    ("a line of the package's own section passed over where it stays",
     '        if (!own && i == 1) {',
     '        if (i == 1) {',
     "batch: a line of the package's own section counts only where it stays"),
    ("/K with a file left takes its note away",
     '            return un_left ? -1 : un_package_finish(jn, 1);',
     '            return un_package_finish(jn, 1);',
     "uninstaller: /K with a file left keeps its note for the next run"),
    ("the communications pair looked for in SYSTEM.INI alone",
     '    for (i = 0; i < 4 && !named; i++) {',
     '    for (i = 0; i < 1 && !named; i++) {',
     "batch: another installation's WIN.INI that names a communications file keeps every pair"),
    ("a retained communications file chosen with the others",
     '        left = r < 0 ? -1 : r == WIN_LEFT;',
     '        left = r < 0 ? -1 : 1;',
     "probe: a communications file and its record alone are incomplete"),
    ("the communications record alone passed over",
     '        return whole ? WIN_FILES : WIN_CLEAN;',
     '        return WIN_CLEAN;',
     "probe: the communications record with its files gone is left"),
    ("a driver that cannot be deleted not told",
     '        warn("cannot delete %s", state < 0 ? file : path);\r\n        un_left = 1;',
     '        warn("cannot delete %s", state < 0 ? file : path);',
     "batch: a driver that cannot be deleted leaves the removal incomplete"),
    ("a recorded group file with no entry chosen with the others",
     '        left = r == GS_KEEP;\r\n        files = r == GS_GONE;',
     '        left = r == GS_KEEP || r == GS_GONE;',
     "group file record: a recorded file with no entry left is incomplete, chosen after those with entries"),
    ("Setup's new group leaves the done mark",
     '        return 1;\r\n    }\r\n    return grp_unrecord(jn, win, 0);',
     '        return 1;\r\n    }\r\n    return 0;',
     "group file record: Setup's new group takes the done mark out"),
    ("Setup's new group leaves the earlier file",
     '        if (k || comm_delete(file))',
     '        if (k)',
     "group file record: Setup's new group deletes the file of a removal that did not finish"),
    ("a removal that cannot be finished lets Setup ask for a group",
     '        if (k || comm_delete(file))\r\n            r = -1;',
     '        if (!k)\r\n            comm_delete(file);',
     "group file record: a removal that cannot be finished: Setup asks for no group, the record kept"),
    ("a section counted in the file no removal takes it out of",
     '                left = ini_sec(x, sec[i][k]) >= 0;',
     '                left = ini_sec(x, sec[0][k]) >= 0 || ini_sec(x, OWNSEC) >= 0;',
     "probe: WIN.INI's sections in SYSTEM.INI are not the package's"),
    ("a value counted in the file no removal takes it out of",
     '    if (!strcmp(win_vals[k][0], "windows") != win_ini ||',
     '    if (0 ||',
     "probe: WIN.INI's sections in SYSTEM.INI are not the package's"),
    ("a driver named by a path counted as the uninstaller's to take out",
     ': !stricmp(val, win_vals[k][2]);',
     ': names_file(val, win_vals[k][2]);',
     "probe: a driver selected by a path, which no removal takes out, is nothing to clean"),
    ("the probe blind to another installation's references",
     '            if (lines_name(t[0], win_drvs[k]) || lines_name(t[1], win_drvs[k]) ||\r\n                drv_named(win_drvs[k]))',
     '            if (lines_name(t[0], win_drvs[k]) || lines_name(t[1], win_drvs[k]))',
     "batch: a driver another installation's line names is retained, as deletion keeps it"),
    ("say prints despite /Q",
     "#endif\r\n        return;\r\n    }\r\n    va_start(ap, fmt);\r\n    vprintf(fmt, ap);",
     "#endif\r\n    }\r\n    va_start(ap, fmt);\r\n    vprintf(fmt, ap);",
     "unattended: /Q leaves out Setup's routine lines"),
    ("Setup moves switches without validating their settings",
     '    sprintf(pair, "%s=%s", m->key, value);\r\n'
     '    reason = *value ? ini_pair_error(pair) : "switch value cannot be moved";',
     '    sprintf(pair, "%s=%s", m->key, value);\r\n'
     '    reason = NULL;',
     "Setup DOS: keep invalid upgrade and O switches while moving valid switches"),
    ("Setup reports the Windows flags deliberately kept on DEVICE",
     '    if (!stricmp(m->name, "WIN") || !stricmp(m->name, "NOVXD") || !stricmp(m->name, "WINVXD:")) {\r\n'
     '        sprintf(pair, "%s=", m->key);',
     '    if (!stricmp(m->name, "WIN") || !stricmp(m->name, "NOVXD") || !stricmp(m->name, "WINVXD:")) {\r\n'
     '        printf("  Keeping %.*s on the DEVICE= line (switch value cannot be moved).\\n", n, word);\r\n'
     '        sprintf(pair, "%s=", m->key);',
     "Setup DOS: keep Windows flags quietly and move the keyed switch"),
    ("Setup omits the rejected switch from its message",
     '        printf("  Keeping %.*s on the DEVICE= line (%s).\\n", n, word, reason);',
     '',
     "Setup DOS: name both invalid switches"),
    ("Setup drops an earlier PCI list",
     '                sprintf(value, "%s,%.*s", prev, count, word + len);',
     '                sprintf(value, "%.*s", count, word + len);',
     "Setup DOS: migrate both repeated PCI lists at the 95-byte limit"),
    ("Setup accepts ambiguous numeric switches",
     '        if (!switch_decimal(m->name, value, word[n]))',
     '        if (0)',
     "Setup DOS: keep ambiguous numeric spellings and automatic reservation"),
    ("Setup drops the explicit default",
     '    RDCU_INI_EXPLICIT_DEFAULTS(KEEP_EXPLICIT)',
     '',
     "Setup DOS: preserve BOM and recognize the same section as INIT"),
    ("Setup publishes an overlong settings file",
     '    return size <= 65536UL;',
     '    return 1;',
     "Setup DOS: refuse an edit beyond the 64 KB file bound"),
    ("keep uninstall omits settings restoration",
     '            if (restore_ini && restore_ini(dir))',
     '            if (0)',
     "Keep DOS INI: failed restore leaves the package path after DEVICE removal"),
    ("new DOS INI loses the template",
     '    bad = fault(ED_WRITE) || (t ? t_write(t, f) :',
     '    bad = fault(ED_WRITE) || (t ? 0 :',
     "DOS INI: create from template"),
    ("commented DOS INI setting stays commented",
     '            if (active < 0 && !comment) {',
     '        if (0) {',
     "DOS INI: uncomment in place and retain CR LF and Ctrl+Z"),
    ("an active default stays active",
     '            int add_semi = active >= 0 && comment;',
     '            int add_semi = 0;',
     "DOS INI: comment the active default and keep other bytes"),
    ("SET accepts an unknown key",
     '        return "unknown setting";', '        return NULL;',
     "DOS INI: refuse an unknown SET key"),
    ("SET accepts an answered key",
     '                return "answered by the driver";', '                return NULL;',
     "DOS INI: refuse an answered SET key"),
    ("SET accepts a test-only key",
     '        return "test-only setting";', '        return NULL;',
     "DOS INI: refuse a test-only SET key"),
    ("SET accepts an out-of-range value",
     '        return "value out of range";', '        return NULL;',
     "DOS INI: refuse an out-of-range SET value"),
    ("SET accepts a malformed controller list",
     'return pci_list_valid(text) ? NULL : "expected up to 16 bb:dd.f locations separated by commas (95 characters)";',
     'return NULL;',
     "DOS INI: refuse a bad SET list"),
    ("SET accepts flag zero",
     '        return "a flag is set by 1";', '        return NULL;',
     "DOS INI: refuse SET flag zero"),
    ("SET accepts a bad number",
     '        return "expected a decimal or 0x hexadecimal number up to 32 bits";', '        return NULL;',
     "DOS INI: refuse a bad SET number"),
    ("a control byte is accepted as text",
     r"((c < 32 && c != '\t') || c == 127)", "0",
     "Setup DOS: keep switches on DEVICE for an unreadable control byte"),
    ("default DOS INI setting is inserted in the wrong place",
     '        at = setting_position(t, sample, row);',
     '        at = setting_end(t);',
     "DOS INI: insert default at template position"),
    ("earlier duplicate DOS INI setting stays active",
     '            sprintf(line, ";%s", t->l[i]);',
     '            sprintf(line, "%s", t->l[i]);',
     "DOS INI: migrate switches and comment earlier duplicate"),
    ("DOS INI upgrade drops the setting comments",
     '            for (j = start; j <= i; j++)',
     '            for (j = i; j <= i; j++)',
     "DOS INI: upgrade adds only the missing block with LF"),
    ("DOS INI upgrade normalizes line endings",
     '    t->eol[at] = eol;',
     '    t->eol[at] = EOL_CRLF;',
     "DOS INI: upgrade adds only the missing block with LF"),
    ("DOS INI loses its end marker",
     '                t->ctrl_z = 1;',
     '                t->ctrl_z = 0;',
     "DOS INI: uncomment in place and retain CR LF and Ctrl+Z"),
    ("DOS INI migration misses adjacent switches",
     '        n = *word ? 1 + strcspn(word + 1, " /\\t\\r\\n") : 0;',
     '        n = *word ? 1 + strcspn(word + 1, " \\t\\r\\n") : 0;',
     "DOS INI: split keyed switches and combine controller masks"),
    ("DOS INI backup is overwritten on upgrade",
     '            if (had && !state && !ini_record_matches(note, path)) {',
     '            if (had && !ini_record_matches(note, path)) {',
     "DOS INI: uninstall restores exact backup on hash match"),
    ("our own unchanged DOS INI is kept as an original",
     '            if (had && !state && !ini_record_matches(note, path)) {',
     '            if (had && !state) {',
     "DOS INI: a rewrite of our own unchanged file keeps no original"),
    ("the settings note a stopped uninstall left stays",
     'if (!keep && f_state(bak) == 0 && f_state(note) == 1 && f_gone(note))',
     'if (0)',
     "DOS INI: a second try removes the note left alone"),
    ("read-only DOS INI is replaced",
     '        if (!ini_fits(t) || (had && !ini_writable(path)))',
     '        if (0)',
     "DOS INI: refuse read-only file"),
    ("DOS INI checksum note is empty",
     '                              fprintf(f, "RDCUINI 1 %ld %08lX\\n", size, crc) < 0);',
     '                              0);',
     "DOS INI: record the written hash"),
    ("uninstall ignores changes to the DOS INI",
     '    if (state && !ini_record_matches(note, path)) {',
     '    if (0) {',
     "DOS INI: uninstall keeps a changed file"),
    ("uninstall never restores the DOS INI backup",
     '        if (!ed_copy || ed_copy(bak, tmp))',
     '        if (1)',
     "DOS INI: uninstall restores exact backup on hash match"),
    ("serial view missing from the journal allowlist",
     '    "RDCUSERP.EXE",\r\n',
     '',
     r'a name the journal may record: C:\RDCUSB\RDCUSERP.EXE'),
    ("a missing communications source is only a warning",
     '    if (comm_sources_ready(src))\r\n        return COMM_PREP_REPORTED;',
     '    if (comm_sources_ready(src))\r\n        return 0;',
     'Communications helper: missing helper source refuses the pair'),
    ("a failed run reports its own note as an interrupted run",
     '    un_own = 1; ',
     '    un_own = 0; ',
     'Communications helper: a failed copy reports no interrupted run'),
    ("an interrupted run is not reported",
     '    if (!un_own)',
     '    if (0)',
     'Communications helper: recovery reports an interrupted run that left a note'),
    ("communications stages are created before the note",
     '    if (stage_note(jn, "STG", plan, n, 3))',
     '    if (0 && stage_note(jn, "STG", plan, n, 3))',
     'Communications helper: restart clears pre-publication communication stages'),
    ("a copy failure leaves communications stages",
     '        un_own = 1;         /* the note is this run\'s: no earlier run to report */\r\n        un_recover(jn, ok);\r\n',
     '',
     'Communications helper: helper copy failure rolls back the driver stage'),
    ("discard the staging note after a failed removal",
     '    if (!bad && f_gone(nt))\r\n        bad = 1;',
     '    if (f_gone(nt))\r\n        bad = 1;',
     'Communications helper: failed stage removal leaves the staging note'),
    ("delete a stage whose bytes cannot be verified",
     '        if (!strcmp(ext, "PSG") || s == 0 || (s == sz[i] && x == cr[i]) ||\r\n            (ver < 3 && f_match(nm[i], s, x)))',
     '        if (ver == 3 || s == 0 || (s == sz[i] && x == cr[i]) || f_match(nm[i], s, x))',
     'Communications helper: recovery keeps unverified stage bytes aside'),
    ("repeat setup changes the ownership record",
     '    if (r > 0 && !helper && ini_set(t, COMMSEC, OWNHELP, "1"))',
     '    if (r > 0 && helper)\r\n        ini_set(t, COMMSEC, OWNHELP, "2");\r\n'
     '    if (r > 0 && !helper && ini_set(t, COMMSEC, OWNHELP, "1"))',
     'Communications helper: second setup keeps the pair, ownership and original backup'),
    ("setup fails to record a helper on upgrade",
     '    if (r > 0 && !helper && ini_set(t, COMMSEC, OWNHELP, "1"))',
     '    if (r > 0 && !helper && !old && ini_set(t, COMMSEC, OWNHELP, "1"))',
     'Communications helper: repair a driver-only installation'),
    ("the communications helper is not copied",
     '        if (sources[k]) {\r\n            bad = ed_copy(sources[k], stage);',
     '        if (k == COMM_HELPER) continue;\r\n'
     '        if (sources[k]) {\r\n            bad = ed_copy(sources[k], stage);',
     'Communications helper: fresh setup copies and records the helper'),
    ("uninstall leaves the communications helper",
     '        if ((files & (1 << i)) && comm_delete(dst[i])) {',
     '        if (i != COMM_HELPER && (files & (1 << i)) && comm_delete(dst[i])) {',
     'Communications helper: uninstall removes the pair and its record'),
    ("the communications journal uses the boot group version",
     'mode == TX_COMM ? 5 : mode == TX_GROUP ? 4',
     'mode == TX_COMM ? 4 : mode == TX_GROUP ? 4',
     "Communications helper: the interrupted communications transaction uses journal version 5"),
    ("the communications helper is omitted from the journal",
     '    if (i == n)\r\n        r = replace_all(jn, n, paths, ed_attrs != NULL, TX_COMM);',
     '    if (i == n) {\r\n'
     '        for (i = COMM_HELPER; i + 1 < n; i++) paths[i] = paths[i + 1];\r\n'
     '        r = replace_all(jn, n - 1, paths, ed_attrs != NULL, TX_COMM);\r\n    }',
     'Communications helper: journal names the helper'),
    ("setup overwrites an unowned communications helper",
     '    if (state && (!old || !helper)) {',
     '    if (0 && state && (!old || !helper)) {',
     'Communications helper: foreign helper is kept'),
    ("a foreign communications driver may be replaced",
     '    if (line == -2 || (line >= 0 && !comm_selects(cur, win, DEFCOMM) &&\r\n'
     '                      !(old && comm_selects(cur, win, COMMDRV)))) {',
     '    if (line == -2) {',
     'Windows communications driver: foreign driver is reported and kept'),
    ("setup reports an overlong comm.drv line as an overfull INI",
     '                     "SYSTEM.INI");\r\n'
     '                return COMM_PREP_REPORTED;',
     '                     "SYSTEM.INI");\r\n'
     '                return -1;',
     "Communications helper: overlong comm.drv line has only its line-specific notice"),
    ("setup overwrites a communications file it does not own",
     '    if (!old && (destination_exists || ini_sec(t, COMMSEC) >= 0)) {',
     '    if (!old && ini_sec(t, COMMSEC) >= 0) {',
     'Windows communications driver: a pre-existing copy is kept without an installation record'),
    ("the communications line is normalized on removal",
     '                t_set(t, line, saved + 1);',
     '                t_set(t, line, "comm.drv=COMM.DRV");',
     "Windows communications driver: restore the exact line alongside the user's edit"),
    ("a communications line added by setup is left behind",
     '                t_del(t, line);\r\n                if (*saved == \'!\')',
     '                if (*saved == \'!\')',
     'Windows communications driver: restore absence exactly'),
    ("removal overwrites a later communications selection",
     '        if (line >= 0 && ini_find(t, "boot", COMMKEY, cur) >= 0 && comm_selects(cur, win, COMMDRV)) {',
     '        if (line >= 0) {',
     'Windows communications driver: a later selection is kept'),
    ("the enhanced-mode warning misses the stock layout",
     '    return has_file(win, "SYSTEM\\\\WIN386.EXE") || has_file(win, "WIN386.EXE");',
     '    return has_file(win, "WIN386.EXE");',
     'Windows communications driver: detect stock SYSTEM/WIN386.EXE'),
    ("absolute paths to the selected communications driver are refused",
     '           !stricmp(path, expected);',
     '           0;',
     'Windows communications driver: stock absolute path is accepted'),
    ("the original communications terminator is lost",
     "                    t->eol[line] = (unsigned char)(saved[1] - '0');",
     "                    t->eol[line] = EOL_CRLF;",
     'Windows communications driver: disk removal restores exact bytes beside unrelated edits'),
    ("an interrupted communications swap strands the driver",
     '    if (ver != 4 && n >= 2 && n <= 4 && tx_comm_rollback(n, fp, ver, ss, sc, rs, rc)) {',
     '    if (0 && ver != 4 && n >= 2 && n <= 4 && tx_comm_rollback(n, fp, ver, ss, sc, rs, rc)) {',
     'Windows communications driver: recover both files before repeat setup'),
    ("an edited INI cannot recover its staged communications driver",
     '            if (live || !ini_backed || !staged || f_move(stage, path[i]))',
     '            if (1)',
     'Windows communications driver: recovery publishes the verified staged driver beside the edited INI'),
    ("recovery loses the original INI attributes",
     '        if (tx_attrs(fp[i], attrs[i], ss[i], sc[i], rs[i], rc[i])) {',
     '        if (0 && tx_attrs(fp[i], attrs[i], ss[i], sc[i], rs[i], rc[i])) {',
     'Windows communications driver: recovery restores the original read-only INI'),
    ("a raw driver basename is required before DOS resolves a selection",
     '    return comm_resolve(value, win, path) && comm_resolve(name, win, expected) &&',
     '    return !stricmp(base(value), name) && comm_resolve(value, win, path) && comm_resolve(name, win, expected) &&',
     'Windows communications driver: stock name with a trailing dot is accepted'),
    ("a communications reference on another drive pins the owned driver",
     '                if (!stricmp(path, expected) ||',
     '                if (!stricmp(base(path), base(expected)) ||',
     "Windows communications driver: another drive's explicit reference leaves this copy free for removal"),
    ("an attribute error is mistaken for an absent communications file",
     '    if (state <= 0)\r\n        return state;\r\n    if (ed_hold',
     '    if (state <= 0)\r\n        return 0;\r\n    if (ed_hold',
     'Windows communications driver: attribute-query error leaves the driver for retry'),
    ("a failed communications delete is reported as complete",
     '    if (comm_file_state(path) != 0) {',
     '    if (0 && comm_file_state(path) != 0) {',
     'Windows communications driver: delete error leaves the driver for retry'),
    ("an unrelated drive-relative driver pins communications ownership",
     '                if ((len == size || len == size - 4) && !strnicmp(name, file, len))',
     '                if ((name != p && len >= 4 && !strnicmp(end - 4, ".DRV", 4)) ||\r\n'
     '                    ((len == size || len == size - 4) &&\r\n'
     '                     !strnicmp(name, file, len)))',
     'Windows communications driver: an unrelated drive-relative name leaves the owned driver free for removal'),
    ("an attribute error after both swaps is reported as an unchanged INI",
     '        return COMM_ATTR_PENDING;\r\n',
     '        return -1;\r\n',
     'Windows communications driver: attribute error reports both live replacements and pending recovery'),
    ("setup reports success with its communications journal left",
     '        return keep || mode == TX_COMM ? COMM_CLEANUP_PENDING : 0;',
     '        return keep ? COMM_CLEANUP_PENDING : 0;',
     'Windows communications driver: setup with its journal left reports pending recovery'),
    ("a startup line of another Windows that names the helper alone not seen",
     'named = r < 0 || (!r && (i ? comm_wide(t) :',
     'named = r < 0 || (!r && (i ? 0 :',
     'Windows communications driver: a startup line that names the helper by no path keeps it'),
    ("another Windows' reference to the driver is not seen",
     '                                 comm_referenced(t, win, target_win) || lines_name(t, COMMHELP)));',
     '                                 lines_name(t, COMMHELP)));',
     'Windows communications driver: another Windows that names the driver by its path keeps it'),
    ("the first uninstall transaction removes the package path despite pending communications cleanup",
     '    if (defer_cfg) {\r\n        /* Drop the file plan, keeping the references from the full preview. */',
     '    defer_cfg = 0;\r\n    if (defer_cfg) {\r\n        /* Drop the file plan, keeping the references from the full preview. */',
     'Windows communications driver: failed cleanup keeps the uninstaller and custom package path'),
    ("the package is kept after successful communications cleanup",
     '        removed = remove_pkg(dir);',
     '        removed = 1;',
     'Windows communications driver: retry removes the last files and custom package directory'),
    ("a /K retry keeps the pending package record",
     '    for (i = keep ? 0 : 1; i < (keep ? 3 : 2); i++) {',
     '    for (i = 1; i < (keep ? 3 : 2); i++) {',
     'Windows communications driver: /K retires the pending record and keeps the custom package'),
    ("the installed uninstaller is deleted before the pending record",
     '        if (removed < 0 || f_gone(note))\r\n'
     '            return -1;\r\n'
     '        flush();\r\n'
     '        if (remove_last(dir, removed))\r\n'
     '            return -1;',
     '        if (removed < 0 || (remove_last(dir, removed)) || f_gone(note))\r\n'
     '            return -1;\r\n'
     '        flush();',
     'Windows communications driver: record deletion failure keeps the installed uninstaller'),
    ("the pending record is retired without publishing the final path",
     '        if (removed >= 0 && un_package_save_note(jn, "FIN", dir))',
     '        if (0)',
     'Windows communications driver: executable deletion failure leaves the final cleanup path'),
    ("the pending record deletion is not flushed before executable deletion",
     '        flush();\r\n        if (remove_last(dir, removed))',
     '        if (remove_last(dir, removed))',
     'Windows communications driver: pending record deletion is flushed before executable deletion'),
    ("the keep decision is not published before retiring the removal records",
     '        if (un_package_save_note(jn, "KEP", dir))',
     '        if (0)',
     'Windows communications driver: keep decision is flushed before retiring either removal record'),
    ("the keep decision is written after the cleanup instead of before it",
     '    if (keep && dir[0]) {\r\n        if (un_package_read(jn, saved) == UN_PACKAGE_KEEP)',
     '    if (0 && keep && dir[0]) {\r\n        if (un_package_read(jn, saved) == UN_PACKAGE_KEEP)',
     'Windows communications driver: failed keep record write leaves the package and its uninstaller alone'),
    ("the deferred replan clears CONFIG.SYS references",
     '        nun = 0;\r\n        un_plan = 1;\r\n        if (edit())',
     '        un_reset();\r\n        un_plan = 1;\r\n        if (edit())',
     'Windows communications driver: deferred Windows deletion honors all CONFIG.SYS references'),
    ("the deferred detach forgets the package path when the config is committed",
     '    if (defer_cfg) {\r\n        if (!keep && dir[0] && un_package_save(jn, dir))',
     '    if (defer_cfg) {\r\n        if (0 && !keep && dir[0] && un_package_save(jn, dir))',
     'Windows communications driver: detached custom path survives journal recovery'),
    ("only the default configuration is checked",
     "                *part = cfg_usb_driver(line, &target, &target_len, 0);",
     "                if (is_section(line))\r\n                    break;\r\n"
     "                *part = cfg_usb_driver(line, &target, &target_len, 0);",
     "INCLUDE block: Setup exits with code 5"),
    ("an attached CONFIG.SYS switch is taken as part of the name",
     "*p == '/' && cfg_driver_name(file, p)",
     "0 && *p == '/'",
     "attached switch: Setup exits with code 5"),
    ("an equals sign in an attached switch hides the driver",
     "        slash = chain ? memchr(s, '/', p - s) : NULL;",
     "        slash = NULL;",
     "attached switch with equals: Setup exits with code 5"),
    ("DEVICEHIGH is ignored by the refusal",
     'strcmp(key, "DEVICE") && strcmp(key, "DEVICEHIGH") &&',
     'strcmp(key, "DEVICE") && (chain || strcmp(key, "DEVICEHIGH")) &&',
     "DEVICEHIGH: Setup exits with code 5"),
    ("INSTALL is ignored by the refusal",
     '(!chain || (!*chain && strcmp(key, "INSTALL") && strcmp(key, "INSTALLHIGH"))))',
     '(!chain || (!*chain && strcmp(key, "INSTALLHIGH"))))',
     "INSTALL: Setup exits with code 5"),
    ("a space cannot introduce the driver path",
     "    else if (!chain)\r\n        return NULL;",
     "    else\r\n        return NULL;",
     "DEVICEHIGH SIZE: Setup exits with code 5"),
    ("FreeDOS line prefixes are left in the command",
     "const char *p = chain ? cfg_prefix(ln) : skipws(ln);",
     "const char *p = skipws(ln);",
     "FreeDOS menu prefix: Setup exits with code 5"),
    ("INSTALLHIGH is ignored by the refusal",
     '(!chain || (!*chain && strcmp(key, "INSTALL") && strcmp(key, "INSTALLHIGH"))))',
     '(!chain || (!*chain && strcmp(key, "INSTALL"))))',
     "INSTALLHIGH: Setup exits with code 5"),
    ("CHAIN targets are skipped",
     "else if (chain_path && quote != QUOTE_OPEN) {",
     "else if (0 && chain_path && quote != QUOTE_OPEN) {",
     "CONFIG.SYS CHAIN conflict: correct Setup exit code"),
    ("nested CHAIN targets are followed",
     "scan_config(next, kind, 0, part, found) < 0",
     "scan_config(next, kind, chains, part, found) < 0",
     "nested CHAIN is ignored: correct Setup exit code"),
    ("a CHAIN target's read result is discarded",
     "if (scan_config(next, kind, 0, part, found) < 0) {",
     "if (scan_config(next, kind, 0, part, found) < 0 && 0) {",
     "unreadable CHAIN target: correct Setup exit code"),
    ("a missing CHAIN target stops Setup",
     "if (scan_config(next, kind, 0, part, found) < 0) {",
     "if (scan_config(next, kind, 0, part, found) != 0) {",
     "missing CHAIN target: correct Setup exit code"),
    ("a missing CHAIN target ends the boot file scan",
     "if (scan_config(next, kind, 0, part, found) < 0) {",
     "r = scan_config(next, kind, 0, part, found);\r\n"
     "                if (r == 1)\r\n                    return fclose(f), 0;\r\n"
     "                if (r < 0) {",
     "conflict after missing CHAIN target: correct Setup exit code"),
    ("a drive that is not ready is treated as absent",
     "if (errno == ENOENT && !setup_critical_seen)",
     "if (errno == ENOENT)",
     "direct critical-error probe: classifies ENOENT as a read error"),
    ("a stale critical error carries into the next open",
     "    setup_critical_seen = 0;\r\n    if (ed_fault",
     "    if (ed_fault",
     "clean /ALL: main returns the expected exit code"),
    ("an oversized line skips its CHAIN target",
     "                if (!long_line && chains && !*part) {",
     "                if (0 && !long_line && chains && !*part) {",
     "long line with unreadable CHAIN target: correct Setup exit code"),
    ("an oversized line accepts an unclosed quoted CHAIN target",
     "else if (chain_path && quote != QUOTE_OPEN) {",
     "else if (chain_path) {",
     "long line with unclosed quoted CHAIN target: correct Setup exit code"),
    ("a root-relative slash path is taken as an option",
     "(!*chain && !cfg_slash_path(s, p))",
     "!*chain",
     "root-relative slash path: Setup exits with code 5"),
    ("a dotted directory is taken as a driver filename",
     '(!strnicmp(dot, ".SYS", 4) || !strnicmp(dot, ".EXE", 4))',
     "strcspn(dot + 1, invalid) == (size_t)(end - dot - 1)",
     "slash path with dotted directory: Setup exits with code 5"),
    ("the leading quote is kept as part of the driver name",
     "    if (quoted)\r\n        p++;\r\n    file = p;",
     "    file = p;",
     "bare quoted driver: Setup exits with code 5"),
    ("an overlong CHAIN path is reported as the boot file",
     "                if (chain_path < 0) {\r\n                    strcpy(found, next);",
     "                if (chain_path < 0) {\r\n                    strcpy(found, path);",
     "CHAIN target path too long: read error names only the unreadable file"),
    ("an input error after partial reading is ignored",
     "if (c == EOF && (ferror(f) || setup_critical_seen || fault(ED_READ))) {\r\n            strcpy(found, path);",
     "if (c == EOF && !n && (ferror(f) || setup_critical_seen || fault(ED_READ))) {\r\n            strcpy(found, path);",
     "read error after partial FDCONFIG.SYS: correct Setup exit code"),
    ("all slashes in a driver path introduce switches",
     "*p == '/' && cfg_driver_name(file, p)",
     "*p == '/'",
     "forward slash path: Setup exits with code 5"),
    ("only a known driver name can introduce an attached switch",
     "*p == '/' && cfg_driver_name(file, p)",
     "*p == '/' && span_equal(file, p - file, \"WINUSB.SYS\")",
     "no active part: Setup continues to normal recovery"),
    ("a trailing quote is kept as part of the driver name",
     "    if (!quoted && p > file && p[-1] == '\"')\r\n        p--;",
     "",
     "trailing quote: Setup exits with code 5"),
    ("an overlong line stops the scan",
     "            if (n == SCAN_WIDTH) {",
     "            if (n == SCAN_WIDTH) {\r\n                fclose(f);\r\n                return -1;",
     "conflict after a long line: correct Setup exit code"),
    ("an overlong line loses names that span chunks",
     "                n = SCAN_OVERLAP;",
     "                n = 0;",
     "long line contains a name across chunks: correct Setup exit code"),
    *[("Setup does not recognize " + part,
       '"' + part + '"', '"IGNORED.SYS"',
       case + ": Setup exits with code 5")
      for part, case in (
          ("WINUSB.SYS", "plain WINUSB"), ("DI1000DD.SYS", "DI1000DD"),
          ("ASPIUHCI.SYS", "ASPIUHCI"), ("ASPIOHCI.SYS", "ASPIOHCI"),
          ("ASPIEHCI.SYS", "ASPIEHCI"), ("USBCD.SYS", "USBCD"),
          ("USBDRV.SYS", "USBDRV"), ("USBASPI.SYS", "INSTALL"))],
    *[("Setup ignores the " + key + " entry in [" + section + "]",
       '{ "' + section + '", ' + key + ', "' + part + '" }',
       '{ "ignored", ' + key + ', "' + part + '" }',
       case + ": Setup exits with code 5")
      for section, key, part, case in (
          ("boot", '"mouse.drv"', "WINMOUSE.DRV", "mouse part"),
          ("386Enh", '"device"', "WINUSB.386", "VxD part"),
          ("windows", '"load"', "WINWHEEL.EXE", "wheel in load"),
          ("windows", '"run"', "WINWHEEL.EXE", "wheel in run"))],
    ("a new PROGMAN.RDU is made during uninstall",
     "    if (!same && !have && keep_original) {",
     "    if (!same && !have) {",
     'Program Manager uninstall transaction: no new PROGMAN.RDU'),
    ("the group backup exception also matches the basename outside Windows",
     "    if (!same && !have && keep_original) {",
     '    if (!same && !have && keep_original && stricmp(base(path), "PROGMAN.INI")) {',
     'Program Manager uninstall transaction: the same name outside Windows gets a backup'),
    ("the original PROGMAN.INI is moved away without installing the staged file",
     "        if (f_move(sp_of(path[i]), path[i])) {",
     '        if (stricmp(base(path[i]), "PROGMAN.INI") && f_move(sp_of(path[i]), path[i])) {',
     'Program Manager uninstall transaction: the group line is removed under the journal'),
    ("an empty load= or run= left behind",
     "            if (value && !*value) {",
     "            if (0) {",
     'no load or run keys before setup: the original keys and user edits kept'),
    ("an empty key from the original removed",
     "        if (ini_find(orig, \"windows\", keys[i], NULL) != -1)",
     "        if (0)",
     'an original empty run key is kept: the original keys and user edits kept'),
    ("a nonempty user entry removed",
     "            if (value && !*value) {",
     "            if (value) {",
     'a program added after setup is kept: the original keys and user edits kept'),
    ("only the first empty key removed",
     "                t_del(t, line);\r\n                end--;",
     "                t_del(t, line);\r\n                end--;\r\n                break;",
     'duplicate keys: every empty load or run is removed and the user entry is kept'),
    ("a section made by setup left behind",
     "    if (ini_sec(orig, \"windows\") < 0 && ini_empty(t, \"windows\"))",
     "    if (0)",
     'the installer made the windows section: the original keys and user edits kept'),
    ("blank lines keep a section made by setup",
     "    if (ini_sec(orig, \"windows\") < 0 && ini_empty(t, \"windows\"))",
     "    if (ini_sec(orig, \"windows\") < 0 && ini_end(t, h) == h + 1)",
     'blank section: a setup section with only blank lines left is removed'),
    ("the kept WIN.INI never used",
     "        if (t_load(orig, bak) == 0)\r\n            win_remove_empty(t, orig, win_took_load);",
     "        if (0)\r\n            win_remove_empty(t, orig, win_took_load);",
     'no load or run keys before setup: the original keys and user edits kept'),
    ("a missing or partly read WIN.INI used as the original",
     "        if (t_load(orig, bak) == 0)\r\n            win_remove_empty(t, orig, win_took_load);",
     "        t_load(orig, bak);\r\n        win_remove_empty(t, orig, win_took_load);",
     'missing WIN.RDU: the empty key is kept without a saved original'),
    ("the line written at the end, past the leading lines",
     "        if (tok[0] && stricmp(tok, \"ECHO\") && stricmp(tok, \"REM\"))\r\n            break;\r\n    }\r\n    if (t_ins(t, i, prog)) {",
     "        ;\r\n    }\r\n    if (t_ins(t, i, prog)) {",
     'a plain AUTOEXEC.BAT: after @ECHO OFF, before WIN: the installed text'),
    ("the line written first, before the leading lines",
     "    if (t_ins(t, i, prog)) {",
     "    if (t_ins(t, 0, prog)) {",
     'a plain AUTOEXEC.BAT: after @ECHO OFF, before WIN: the installed text'),
    ("a REM line not passed",
     "if (tok[0] && stricmp(tok, \"ECHO\") && stricmp(tok, \"REM\"))",
     "if (tok[0] && stricmp(tok, \"ECHO\"))",
     'empty, REM and ECHO lines passed, before GOTO: the installed text'),
    ("an empty line not passed",
     "if (tok[0] && stricmp(tok, \"ECHO\") && stricmp(tok, \"REM\"))",
     "if (stricmp(tok, \"ECHO\") && stricmp(tok, \"REM\"))",
     'empty, REM and ECHO lines passed, before GOTO: the installed text'),
    ("a line there not looked for: a second line written",
     "    if (i < t->n) {\r\n        e = wapi_word(t->l[i], tok);",
     "    if (0) {\r\n        e = wapi_word(t->l[i], tok);",
     "a redirection after the program's word kept: the installed text"),
    ("a line there kept as it was, whatever its folder",
     "        t_set(t, i, line);\r\n        say(\"  %s\\n\", line);\r\n        return 0;\r\n    }\r\n    for (i = 0;",
     "        say(\"  %s\\n\", line);\r\n        return 0;\r\n    }\r\n    for (i = 0;",
     "a redirection after the program's word kept: the installed text"),
    ("a line naming this folder's file without its extension rewritten",
     " || (!strchr(base(tok), '.') && strlen(tok) + 4 == strlen(prog)\r\n                                    && !strnicmp(tok, prog, strlen(tok))))",
     ")",
     "this folder's file with a pipe after it: kept: the installed text"),
    ("a line naming the program by another folder's path taken as this folder's",
     "        if (!stricmp(tok, prog) || (",
     "        if (!stricmp(base(tok), base(prog)) || (",
     "a redirection after the program's word kept: the installed text"),
    ("what is before the program's word not kept",
     "        memcpy(line, t->l[i], at);\r\n        strcpy(line + at, prog);",
     "        strcpy(line, prog);",
     "a line of another folder: its program made this folder's, LH and the rest kept: the installed text"),
    ("what is after the program's word not kept",
     "        strcpy(line + at, prog);\r\n        strcat(line, e);",
     "        strcpy(line + at, prog);",
     "a redirection after the program's word kept: the installed text"),
    ("only the first line taken out by the uninstaller",
     "            t_del(t, i);\r\n            n++;\r\n        } else\r\n            i++;\r\n    }\r\n    return n;\r\n}\r\n\r\n/* ----",
     "            t_del(t, i);\r\n            return 1;\r\n        } else\r\n            i++;\r\n    }\r\n    return n;\r\n}\r\n\r\n/* ----",
     "two lines: the first given the folder's, both taken out: the lines the uninstall takes out"),
    ("a line that runs it not found",
     "        if (is_wapi(t->l[i]))\r\n            return 1;",
     "        if (0 && is_wapi(t->l[i]))\r\n            return 1;",
     "a redirection after the program's word kept: a line that runs it found, and only such a line"),
    ("a REM line naming it taken out by the uninstaller",
     "        if (is_wapi(t->l[i])) {\r\n            say(\"  removing: %s\\n\", t->l[i]);",
     "        if (strstr(t->l[i], \"RDCUWAPI\")) {\r\n            say(\"  removing: %s\\n\", t->l[i]);",
     "this folder's file with a pipe after it: kept: the lines the uninstall takes out"),
    ("the program's word not ended at a redirection or a pipe",
     "    char *r = strpbrk(tok, \"<>|\");",
     "    char *r = NULL;",
     "a redirection after the program's word kept: the installed text"),
    ("a redirection's operator lost from the rest of the line",
     "        e -= strlen(r);",
     "        e -= strlen(r) - 1;",
     "a redirection after the program's word kept: the installed text"),
    ("no room for the line not refused",
     "    if (t_ins(t, i, prog)) {\r\n        printf(\"  AUTOEXEC.BAT is too long\\n\");\r\n        return CFG_NOROOM;",
     "    if (t_ins(t, i, prog)) {\r\n        printf(\"  AUTOEXEC.BAT is too long\\n\");\r\n        return 0;",
     'RDCUWAPI.COM: no room for its line: refused'),
    ("a folder whose program does not fit not refused",
     "    if (!path_join(prog, dir, WAPICOM)) {",
     "    if (!path_join(prog, dir, WAPICOM) && 0) {",
     "RDCUWAPI.COM: a folder whose program's path does not fit: refused"),
    ("a line too long for the folder's program not refused, the line left",
     "            printf(\"  The RDCUWAPI line is too long\\n\");\r\n            return CFG_NOROOM;",
     "            printf(\"  The RDCUWAPI line is too long\\n\");\r\n            return 0;",
     "RDCUWAPI.COM: a line too long for the folder's program: refused"),
    ("SYSTEM.INI loaded for an edit loses its end marker",
     "            if (mode != LOAD_TEXT && eol == EOL_NONE && c == 0x1A) {",
     "            if (mode == LOAD_STRICT && eol == EOL_NONE && c == 0x1A) {",
     "Windows communications driver: marker: setup keeps the Ctrl-Z at the end of SYSTEM.INI"),
    ("the staged text's size and CRC-32 leave out the end marker",
     "    if (t->ctrl_z) {\r\n        c = crc_add(c, (const unsigned char *)\"\\032\", 1);",
     "    if (0) {\r\n        c = crc_add(c, (const unsigned char *)\"\\032\", 1);",
     "Windows communications driver: marker: setup keeps the Ctrl-Z at the end of SYSTEM.INI"),
    ("the end marker is not written back",
     "    if (t->ctrl_z && fputc(0x1A, f) == EOF)",
     "    if (0 && fputc(0x1A, f) == EOF)",
     "Windows communications driver: marker: setup keeps the Ctrl-Z at the end of SYSTEM.INI"),
    ("bytes after the end marker dropped, not refused",
     "                    int result = ferror(f) ? -1 : INI_NOT_TEXT;",
     "                    int result = ferror(f) ? -1 : mode == LOAD_STRICT ? INI_NOT_TEXT : 0;",
     "Windows communications driver: marker: setup leaves a SYSTEM.INI with bytes after its Ctrl-Z as it was"),
    ("the removal puts the kept original back over a Ctrl-Z added since Setup",
     "               o->ctrl_z == t->ctrl_z;",
     "               1;",
     "Windows communications driver: marker: removal keeps a Ctrl-Z added since Setup and leaves the original"),
    ("the removal reads the kept original without its end marker",
     "(t->marked ? t_load_marked(o, bak) : t_load(o, bak))",
     "t_load(o, bak)",
     "Windows communications driver: marker: removal leaves out a Ctrl-Z dropped since Setup and keeps the original"),
    ("a text that keeps its end marker is not recorded as one",
     "    t->marked = (unsigned char)(mode != LOAD_TEXT);",
     "    t->marked = 0;",
     "Windows communications driver: marker: removal leaves out a Ctrl-Z dropped since Setup and keeps the original"),
    ('a version with a leading zero read',
     "        if (!isdigit((unsigned char)*s) || (s[0] == '0' && isdigit((unsigned char)s[1])))",
     '        if (!isdigit((unsigned char)*s))',
     'state: the version: a version with a leading zero is not a version'),
    ('the version compare stops at the first number',
     '    for (i = 0; i < 4; i++)\r\n        if (a[i] != b[i])\r\n            return a[i] < b[i] ? -1 : 1;',
     '    for (i = 0; i < 1; i++)\r\n        if (a[i] != b[i])\r\n            return a[i] < b[i] ? -1 : 1;',
     'state: the version: 0.1.0.1 is newer than 0.1.0.0'),
    ('a repeated version key read',
     '                if (have_ver || st_vparse(v, s->ver))',
     '                if (st_vparse(v, s->ver))',
     'state: the file: a repeated key makes the file damaged'),
    ('Windows keys read with gaps',
     '    for (k = 0; k < nwin; k++)\r\n        if (!got[k])\r\n            goto damaged;\r\n',
     '',
     'state: the file: Windows keys not numbered 1 to n makes the file damaged'),
    ('a relative Windows path read',
     '            if (!w || got[w - 1] || !st_path_ok(v))',
     '            if (!w || got[w - 1])',
     'state: the file: a Windows path that is not absolute makes the file damaged'),
    ('the other sections dropped when the state is written',
     '    for (k = STS_WRITTEN; k < STS_N; k++) {',
     '    for (k = STS_N; k < STS_N; k++) {',
     'state: the file: the state written back as it was read, the other sections with it'),
    ('a save of the same text makes a transaction',
     '    if (same)\r\n        goto done;\r\n    f_stage(tmp, path, "$$$");',
     '    f_stage(tmp, path, "$$$");',
     'state transaction: a save of the same text makes no transaction'),
    ('the state replaced outside the journal',
     '    if (f_replace(jn, path)) {\r\n        printf("  Cannot replace %s; it is as it was\\n", path);',
     '    remove(path);\r\n    if (rename(tmp, path)) {\r\n        printf("  Cannot replace %s; it is as it was\\n", path);',
     'state transaction: the state written through the journal, the journal gone'),
    ('a 17th Windows reported as recorded',
     '    if (s->nwin == ST_MAXWIN || !st_path_ok(dir))\r\n        return -1;',
     '    if (s->nwin == ST_MAXWIN)\r\n        return 1;\r\n    if (!st_path_ok(dir))\r\n        return -1;',
     'Windows list: a 17th is refused'),
    ('pruning takes off what is not clean',
     '        if (pending(s->win[i]) == WIN_CLEAN) {',
     '        if (pending(s->win[i]) != WIN_LEFT) {',
     'Windows list: pruning takes off only the installations with nothing left'),
    ('the probe skips the SYSTEM folder',
     '    for (k = 0; win_drvs[k] && !left; k++) {',
     '    for (k = 0; win_drvs[k] && 0; k++) {',
     'probe: a package driver in SYSTEM that no line names is incomplete'),
    ('the probe skips the program group',
     '                    group = win_group(win, val);',
     '                    group = 0;',
     "probe: the package's group is left"),
    ('a newer version goes ahead',
     '    if (c > 0) {\r\n        printf("Version %s is installed',
     '    if (c > 1) {\r\n        printf("Version %s is installed',
     'state check: a newer version refuses with 6'),
    ('a damaged state not told apart',
     '    if (r == ST_DAMAGED) {\r\n        printf("%s is damaged: nothing changed.',
     '    if (0) {\r\n        printf("%s is damaged: nothing changed.',
     'state check: a damaged state refuses with 1, naming the file and the ways on'),
    ('an unversioned installation upgraded unsaid',
     '            say("Upgrading the installation in %s, made before versions were recorded\\n", dir);\r\n',
     '',
     'state check: an installation from before versions is upgraded and said so'),
    ('RDCUSND.VOL replaced',
     '    return there && !stricmp(name, "RDCUSND.VOL");',
     '    return 0 && there && !stricmp(name, "RDCUSND.VOL");',
     'state: RDCUSND.VOL is never replaced'),
    ("the log's lines not ended",
     'fputs("\\r\\n", f) == EOF || fault(ED_WRITE)',
     'fputs("", f) == EOF || fault(ED_WRITE)',
     'state: log: one line per call, ended by CR LF, added after the earlier lines'),
    ('the log written anew each time',
     '    f = fopen(lg_path, "ab");',
     '    f = fopen(lg_path, "wb");',
     'state: log: one line per call, ended by CR LF, added after the earlier lines'),
    ('recovery renames while it is looked at',
     '    if (tx_look) {\r\n        tx_acts = 1;\r\n        return 0;\r\n    }\r\n    if (fault(ED_RENAME) || (ed_hold',
     '    if (fault(ED_RENAME) || (ed_hold',
     'journal state: nothing acted on'),
    ('a refused journal told as none',
     '    return r ? TXS_REFUSE : tx_acts ? TXS_SETTLE : TXS_NONE;',
     '    return tx_acts ? TXS_SETTLE : TXS_NONE;',
     'journal state: a journal not in its form is refused'),
    ('the journal does not admit the state file and the log',
     '    STFILE, STLOG,\r\n',
     '',
     'state: the journal may record the state file and the log'),
    ("the uninstaller's state hook not called",
     '    if (un_state && un_state())\r\n        return -1;\r\n',
     '',
     'uninstaller: the state hook runs after the edits'),
    ('/SHOW says every recorded installation set up',
     '        fprintf(out, "  %s: %s\\n", s->win[i], p < 0 ? "cannot be read" : how[p]);',
     '        fprintf(out, "  %s: %s\\n", s->win[i], how[1]);',
     '/SHOW: a recorded installation with nothing left is said so'),
    ('/SHOW lists recorded installations as not recorded',
     '        if (st_win(s, found[i]) >= 0 || !WIN_TODO(win_pending(found[i])))',
     '        if (!WIN_TODO(win_pending(found[i])))',
     '/SHOW: an installation found set up and not recorded'),
    ('a value of the other sections read unchecked',
     '        if (!st_val_ok(sec, v))\r\n            goto damaged;\r\n',
     '',
     'state: the values: a written record with no CRC-32 makes the file damaged'),
    ('a mark other than taken or kept read',
     '        return !strcmp(v, "taken") || !strcmp(v, "kept");',
     '        return 1;',
     'state: the values: a mark other than taken or kept makes the file damaged'),
    ('a relative group file path read',
     '    return st_path_ok(p) && !st_sizecrc(sp + 1, &size, &crc);',
     '    return !st_sizecrc(sp + 1, &size, &crc);',
     'state: the values: a group file record whose path is not absolute makes the file damaged'),
    ('a written size with a leading zero read',
     "    if (!isdigit((unsigned char)*v) || (v[0] == '0' && v[1] != ' '))",
     '    if (!isdigit((unsigned char)*v))',
     'state: the values: a written size with a leading zero makes the file damaged'),
    ('a key or value out of its form set',
     '    if (!st_path_ok(key) || strlen(val) >= sizeof(s->e[0].val) || !st_val_ok(sec, val))',
     '    if (strlen(val) >= sizeof(s->e[0].val))',
     'state: the values: a value or key out of its form not set'),
    ('the mark taken not saved before the copy',
     '    return st_set(st_cur, STS_ORIGINALS, path, "taken") || st_keep(jn) ? -1 : 1;',
     '    return st_set(st_cur, STS_ORIGINALS, path, "taken") ? -1 : 1;',
     'originals: a first original: the mark taken saved before the copy'),
    ('a mark without its .RDU counted as one',
     '    /* a mark whose .RDU is missing counts as none: the mark first, the copy after it */\r\n',
     '    if (st_find(st_cur, STS_ORIGINALS, path) >= 0)\r\n        return 0;\r\n',
     'originals: a mark whose .RDU is missing counts as none'),
    ('an .RDU found with no mark left unmarked',
     '        return st_set(st_cur, STS_ORIGINALS, path, "kept") || st_keep(jn) ? -1 : 0;',
     '        return 0;',
     'originals: an .RDU found with no mark is marked kept, and saved'),
    ('a kept original replaced',
     '    if (!st_cur)\r\n        return !have;\r\n    if (have) {',
     '    if (!st_cur)\r\n        return !have;\r\n    if (0) {',
     'originals: a kept original is never replaced'),
    ('the written bytes not recorded',
     '    return st_written(path, size, crc) || st_keep(jn) ? -1 : 0;',
     '    return 0;',
     "originals: Setup's edit: the original taken, the written bytes recorded"),
    ('a whole original without the written test',
     '    if (i < 0 || st_sizecrc(st_cur->e[i].val, &size, &crc) || !f_match(path, size, crc)) {',
     '    if (i < 0 || st_sizecrc(st_cur->e[i].val, &size, &crc)) {',
     "whole original: a change since this package's edit: the written test refuses the whole original"),
    ('a whole original from one marked kept',
     '    if (i < 0 || strcmp(st_cur->e[i].val, "taken")) {',
     '    if (i < 0) {',
     'whole original: an original marked kept: key by key, the original kept'),
    ('a whole original with a saved value not valid',
     '    if (sav_bad) {\r\n        printf("  %s: a saved value',
     '    if (0) {\r\n        printf("  %s: a saved value',
     'whole original: its owner file gone, its driver left in SYSTEM: mouse.drv written, the original kept'),
    ('the .RDU given back keeps its keys',
     '        else if (st_unset(st_cur, STS_ORIGINALS, un[k].path) |\r\n                 st_unset(st_cur, STS_WRITTEN, un[k].path))\r\n            gone = 1;\r\n',
     '',
     'whole original: all three tests hold: the original back whole, its .RDU and keys deleted'),
    ('the keys taken out not saved',
     '    if (gone && st_keep(jn))',
     '    if (0 && st_keep(jn))',
     'whole original: all three tests hold: the original back whole, its .RDU and keys deleted'),
    ("a stale mark kept over the uninstaller's copy",
     '        if (st_unset(st_cur, STS_ORIGINALS, path) && st_keep(jn)) {',
     '        if (0) {',
     "whole original: the uninstaller's copy of a changed file: a stale mark taken out first"),
    ('CONFIG.SYS refreshed over its kept original',
     '        if (cfg_had && take && !state) {',
     '        if (cfg_had && (fresh || !state)) {',
     "originals: CONFIG.SYS's kept original is never replaced by Setup's edit"),
    ("CONFIG.SYS's edit not recorded",
     '    if (!r && config && st_wrote(jn, cfg))',
     '    if (0)',
     "originals: CONFIG.SYS's edit recorded after it"),
    ("another rdc package's driver valid with no owner file",
     '        ok = text && pkg_platown_lists(text, 3, win);',
     '        ok = 1;',
     'whole original: its owner file gone, its driver left in SYSTEM: mouse.drv written, the original kept'),
    ("rdc-winhid's driver valid with no owner file",
     '        ok = text && pkg_rdchown_claims(text, name, ver, sizeof(ver)) == 1;',
     '        ok = 1;',
     "saved value: rdc-winhid's driver with no owner file is not valid"),
    ("an rdc package's other file valid",
     '        return strnicmp(name, "RDC", 3) != 0;',
     '        return 1;',
     "saved value: an rdc package's other file is not valid"),
    ('a saved driver valid with no file',
     '    if (f_state(file) != 1)\r\n        return 0;\r\n    if (!stricmp(name, "PLATMOU.DRV")) {',
     '    if (!stricmp(name, "PLATMOU.DRV")) {',
     'saved value: a driver of no rdc package: valid only where it is in SYSTEM'),
    ('a saved path elsewhere valid',
     '    if (name != v && (strlen(v) != strlen(file) || stricmp(v, file)))\r\n        return 0;\r\n',
     '',
     "saved value: a path is valid only where it names the SYSTEM folder's driver"),
    ("Windows' own mouse driver not valid",
     "    if ((slot == 'm' && !stricmp(v, own[0]))",
     "    if ((slot == 'm' && 0)",
     "saved value: Windows' own driver for its slot"),
    ('a key saved as absent not valid',
     '    if (!*v)\r\n        return 1;\r\n    if ((slot',
     '    if ((slot',
     'saved value: a key saved as absent is always valid'),
    ('a saved mouse driver put back whatever it is',
     '        if (mouse_old[0] && !sav_check(win, \'m\', "boot", "mouse.drv", mouse_old, DEFMOUSE)) {',
     '        if (0) {',
     'key by key: a saved mouse driver that is gone: mouse.drv written'),
    ('a saved sound driver put back whatever it is',
     '            if (!sav_check(win, \'s\', "boot", "sound.drv", old, "sound.drv"))\r\n                strcpy(old, "sound.drv");\r\n',
     '',
     'key by key: a saved sound driver that is gone: sound.drv written'),
    ('a saved [drivers] driver put back whatever it is',
     '        if (ini_find(t, OWNSEC, sndolds[i], old) >= 0 && old[0] &&\r\n            sav_check(win, \'d\', "drivers", sndkeys[i], old, NULL)) {',
     '        if (ini_find(t, OWNSEC, sndolds[i], old) >= 0 && old[0]) {',
     'key by key: a saved [drivers] driver that is gone: the key removed'),
    ('a saved communications line put back whatever it is',
     '                if (!sav_check(win, \'c\', "boot", COMMKEY, cur, "comm.drv"))',
     '                if (0)',
     'key by key: a saved communications driver that is gone: comm.drv written'),
    ('a changed description rewritten',
     '        if (st_cur && (ours < 0 || stricmp(cur, MOUSEDESC))) {',
     '        if (0) {',
     'key by key: a description changed since is left'),
    ("the probe misses the package's values",
     '                left = win_val(x, k, i == 0);',
     '                left = 0;',
     "pending cleanup: the package's [drivers] value is left"),
    ('a named driver counted as incomplete',
     '            if (lines_name(t[0], win_drvs[k]) || lines_name(t[1], win_drvs[k]) ||\r\n                drv_named(win_drvs[k]))',
     '            if (0)',
     'pending cleanup: a driver that a line still names: retained, the file named'),
    ('retained before incomplete',
     '    return left ? WIN_LEFT : files ? WIN_FILES : win_kept[0] ? WIN_KEPT : WIN_CLEAN;',
     '    return left ? WIN_LEFT : win_kept[0] ? WIN_KEPT : files ? WIN_FILES : WIN_CLEAN;',
     'pending cleanup: one driver named and one not: incomplete, not retained'),
    ('the probe skips the recorded group file',
     '        files = r == GS_GONE;',
     '',
     'group file record: a recorded file with no entry left is incomplete, chosen after those with entries'),
    ('the probe takes a group after a done mark',
     '        } else if (!rec) {',
     '        } else {',
     "group file record: after a done mark a group of that name is the user's"),
    ('the incomplete chosen with the others',
     '            at = tries[i] * 4L + (state[i] == WIN_LEFT ? 0 : 2) + !rec[i];',
     '            at = tries[i] * 4L + !rec[i];',
     'pending cleanup: more than 16: 16 taken, entries first and recorded first, the incomplete last'),
    ('the found chosen before the recorded',
     '            at = tries[i] * 4L + (state[i] == WIN_LEFT ? 0 : 2) + !rec[i];',
     '            at = tries[i] * 4L + (state[i] == WIN_LEFT ? 0 : 2) + rec[i];',
     'pending cleanup: more than 16: 16 taken, entries first and recorded first, the incomplete last'),
    ('those a batch left pending chosen again first',
     '            at = tries[i] * 4L + (state[i] == WIN_LEFT ? 0 : 2) + !rec[i];',
     '            at = (state[i] == WIN_LEFT ? 0 : 2) + !rec[i];',
     'pending cleanup: those a batch left pending wait for every other one'),
    ('a changed recorded file counted as left',
     '        files = r == GS_GONE;',
     '        files = r == GS_GONE || r == GS_STAY;',
     'group file record: a recorded file that was changed since is nothing to clean'),
    ('another key that names the group file left',
     '        if (n < pm_nfiles && pm_remove_key(t, k))\r\n            return -1;',
     '        if (n < pm_nfiles)\r\n            return pm_remove_key(t, k);',
     'the program group: every key that names the same group file goes, another folder\'s stays'),
    ('an INI file that cannot be edited taken for cleaning',
     '    if (left < 0 || (!whole && (left || files)))',
     '    if (left < 0)',
     'probe: an INI file the uninstaller cannot edit is not taken for cleaning'),
    ('an empty key that Setup added not seen',
     '                left = x->n != k;',
     '',
     'probe: an empty key that Setup added is left'),
    ('a communications section in WIN.INI taken as a record',
     '            comm |= i == 1 && ini_sec(x, COMMSEC) >= 0;',
     '            comm |= ini_sec(x, COMMSEC) >= 0;',
     'probe: a communications section in WIN.INI is no record'),
    ('an empty [drivers] that was there before Setup taken out',
     '    if (taken && ini_find(t, OWNSEC, MADESND, old) >= 0 && ini_empty(t, "drivers"))',
     '    if (taken && ini_empty(t, "drivers"))',
     'probe: an empty [drivers] goes only where Setup made it'),
    ('an empty [drivers] taken out by the mark alone',
     '    if (taken && ini_find(t, OWNSEC, MADESND, old) >= 0 && ini_empty(t, "drivers"))',
     '    if (ini_find(t, OWNSEC, MADESND, old) >= 0 && ini_empty(t, "drivers"))',
     "probe: an empty [drivers] that none of Setup's keys was in stays"),
    ('the incomplete not counted as pending',
     '        if (WIN_TODO(state[i]))\r\n            ++*todo;',
     '        if (state[i] == WIN_LEFT)\r\n            ++*todo;',
     'pending cleanup: more than 16: 16 taken, entries first and recorded first, the incomplete last'),
    ('the references of an installation not cleaned unread',
     '    if (!r)\r\n        un_scan(t);\r\n    t_free(t);\r\n    return r < 0',
     '    t_free(t);\r\n    return r < 0',
     'pending cleanup: the references of an installation not cleaned keep its files'),
    ('a changed group file taken with its entry',
     '        return r ? GS_KEEP : GS_LEFT;',
     '        return GS_KEEP;',
     'group file record: an entry naming a changed file: left'),
    ('a changed group file deleted with no entry',
     '    return r ? GS_GONE : GS_STAY;',
     '    return GS_GONE;',
     'group file record: no entry, the file changed: left'),
    ("the group file's entry not found",
     '        entry = !grp_key(t, k, key, val) && pm_names(win, val, file);',
     '        entry = 0;',
     'group file record: the entry and the file as recorded: the cleanup as built, the record kept'),
    ('a done mark not read',
     '        return r == 2 ? GS_DONE : GS_NONE;',
     '        return GS_NONE;',
     'group file record: the record replaced by a done mark'),
    ('the group file record not saved',
     '    return st_set(st_cur, STS_GROUPS, win, v) || st_keep(jn) ? -1 : 0;',
     '    return st_set(st_cur, STS_GROUPS, win, v) ? -1 : 0;',
     'group file record: the record written before the edit, in its own transaction'),
    # record 0048, sections 10.4 and 10.5: each configuration's selector, the plan's
    # selectors, the other packages' lines before the driver's, the memory figure's lines
    ("the move into the settings file takes the selector off the line",
     '    if (!stricmp(m->name, "WIN") || !stricmp(m->name, "NOVXD") || !stricmp(m->name, "WINVXD:")) {',
     '    if (!stricmp(m->name, "WIN") || !stricmp(m->name, "NOVXD")) {',
     "Setup DOS: the move into the settings file leaves the selector on the line, quietly"),
    ("a line's own selector not read",
     "                if (pkg_vxd_words(o, sel[j], SELMAX, NULL) < 0)",
     "                if (0)",
     "selector: a new /O list keeps the line's own selector"),
    ("a selector of the switches given written",
     "    pkg_vxd_strip(base);\r\n",
     "",
     "selector: a selector in the switches given is not written"),
    ("configurations of two selectors given one place",
     "                        else if (strcmp(sel[f], sel[j]))\r\n                            break;",
     "                        else if (0)\r\n                            break;",
     "selector: each configuration keeps its own selector, in its own block"),
    ("one configuration's selector written at every place",
     "                if (cfg_line(line, dir, base, sel[f]) || t_ins(x, m + 1, line)) {",
     "                if (cfg_line(line, dir, base, sel[0]) || t_ins(x, m + 1, line)) {",
     "selector: each configuration keeps its own selector, in its own block"),
    ("a configuration with no place after the other packages not passed over",
     "                        at[j] = -1;\r\n                        skip |= 1u << j;\r\n",
     "",
     "selector: a configuration with no place after the platform's line gets no line, with a warning"),
    ("any line after the block taken as the other packages'",
     "                    if (seq[q] >= e && is_other(x->l[seq[q]])) {",
     "                    if (seq[q] >= e) {",
     "selector: with no other package's line there, no one place is still nothing written"),
    ("rdc-winhid's line not known",
     ' || dev_line(ln, "RDCHDRV.SYS", NULL, NULL);',
     ';',
     "selector: a configuration with no place after rdc-winhid's line gets no line"),
    ("a configuration passed over with no warning",
     "                    if (skip >> j & 1)\r\n                        warn(",
     "                    if (0)\r\n                        warn(",
     "selector: a configuration with no place after the platform's line gets no line, with a warning"),
    ("a configuration passed over still required to load the driver",
     "        if (!x || (skip >> c & 1)) {",
     "        if (!x) {",
     "selector: a configuration with no place after the platform's line gets no line, with a warning"),
    ("the plan says what it would write",
     '        cfg_quiet = 1;\r\n        cfg_add(x, dir, "");',
     '        cfg_add(x, dir, "");',
     "selector: the plan says nothing"),
    ("the plan written into the text",
     '        cfg_add(x, dir, "");\r\n        cfg_quiet = 0;',
     '        cfg_add(t, dir, "");\r\n        cfg_quiet = 0;',
     "selector: the run's new line has no selector of its own; the text as it is has no line"),
    ("a selector of 0 taken as effective",
     "            r |= pkg_vxd_words(o, NULL, 0, &on) > 0 ? on : 2;",
     "            r |= pkg_vxd_words(o, NULL, 0, &on) > 0 ? 1 : 2;",
     "selector: a selector of 0 is no selector, and the file's is not read"),
    ("the memory figure's configurations not named",
     "                fn(arg, names[j], o);",
     '                fn(arg, "", o);',
     "selector: each configuration that loads the driver, with its name and its line's switches"),
    ("the file of a numbered driver line without = not read",
     "    return dev_line(ln, name, path, NULL) || menu_file(ln, name, path);",
     "    return dev_line(ln, name, path, NULL);",
     "the uninstaller: the file a numbered line with no = names"),
    ('a selector written beside /NOVXD',
     '    if (cfg_sel_add && !sel[0] && !pkg_has_switch(base, "NOVXD"))',
     '    if (cfg_sel_add && !sel[0])',
     'enhanced mode step: /NOVXD gets no selector'),
    ("the line's own selector overwritten",
     '    if (cfg_sel_add && !sel[0] && !pkg_has_switch(base, "NOVXD"))',
     '    if (cfg_sel_add && !pkg_has_switch(base, "NOVXD"))',
     "enhanced mode step: the line's own selector is kept"),
    ('a line with /NOVXD counted as naming an image',
     'if (dev_line(x->l[i], SYSFILE, NULL, o) && !pkg_has_switch(o, "NOVXD"))',
     'if (dev_line(x->l[i], SYSFILE, NULL, o))',
     "enhanced mode step: the lines' images, the text not changed"),
    ("switches that do not fit are cut at the record's end",
     'if (strlen(from) < size) {',
     'strncpy(to, from, size - 1), to[size - 1] = 0;\n    if (1)\n        return;\n    if (0) {',
     'lapkeys: switches far along are all kept'),
    ('a switch of the record cut in two',
     'if (len + (len != 0) + n >= size)\r\n                continue;',
     'if (len + (len != 0) + n >= size && len + 2 >= size)\r\n                continue;\r\n            '
     'if (len + (len != 0) + n >= size)\r\n                n = size - len - 2;',
     'lapkeys: no switch is cut in two'),
    ("the platform's lines not compared for a change at the next start",
     'for (k = 0; k < 2; k++)\r\n        for (i = j = 0; ; i++, j++) {',
     'for (k = 0; k < 1; k++)\r\n        for (i = j = 0; ; i++, j++) {',
     'laplines: DEVICE=C:\\RDCUSB\\PLATDRV.SYS /M:RDCULAPI'),
    ('a changed switch not seen at the next start',
     'if (strcmp(a->l[i], b->l[j]))\r\n                return 0;',
     ';',
     'laplines: a switch changed'),
    ("an earlier change's switched-off lines left beside the new ones",
     'if (dead_line(is->l[i], LAPSYS, dir)',
     'if (0 && dead_line(is->l[i], LAPSYS, dir)',
     "pending, how many: an earlier change's line"),
    ('a line that goes not kept until the switch',
     'if (t_ins(is, at, line)) {',
     'if (0) {',
     'pending, the old until the switch: a line that goes'),
    ('a line that goes put behind one that stays',
     'lap_of_part(was->l[k]) && !stays[k]; k++)',
     'lap_of_part(was->l[k]); k++)',
     "pending, the old until the switch: the platform's away"),
    ('lines no start could tell apart switched',
     'if (lap_of_part(is->l[i]) &&\r\n                !strcmp(',
     'if (0 &&\r\n                !strcmp(',
     'pending, how many: only the first character'),
    ('a line that comes not switched off',
     "line[h] = ';';",
     'line[h] = first;',
     'pending, how many: a line that comes'),
    ('a SHELL= line naming another file of the same size taken',
     'same = fread(y, 1, sizeof(y), g) == n && !memcmp(x, y, n) &&', 'same = fread(y, 1, sizeof(y), g) == n &&',
     'shell: SHELL=C:\\DOS\\OTHER.COM /P'),
    ('a SHELL= line on another drive taken',
     'if (toupper((unsigned char)p[0]) != toupper((unsigned char)drv))\r\n                return 0;', ';',
     'shell: SHELL=D:\\DOS\\COMMAND.COM /P'),
    ("another folder's switched-off line taken for ours",
     'return !stricmp(d, dir) ||', 'return 1 ||', "lappending: and leaves the user's"),
    ("a removal leaving an earlier change's switched-off lines",
     'if (dir[0])\r\n        cfg_dead(t, dir);', ';', 'lappending: a removal takes the switched-off lines of ours out'),
    ("a line with '!' or '?' switched",
     "if (first == '!' || first == '?' || n == max", 'if (n == max',
     "pending, how many: a line with '!' that comes"),
    ('two menu numbers with one text switched', 'if (f[i].first != f[j].first) {', 'if (0) {',
     'pending, how many: two menu numbers with one text'),
    ("a key of the user's in Setup's section taken out with Setup's",
     'if ((!keep || stricmp(ours[k], keep)) && ini_value(t->l[j], ours[k])) {', 'if (*skipws(t->l[j])) {',
     "whole original: a change since this package's edit: the written test refuses the whole original"),
    ('a LASTDRIVE=Z in a menu block taken out',
     'i < t->n && !n && !is_section(t->l[i]); i++) {', 'i < t->n; i++) {', 'own: one LASTDRIVE=Z, before any block'),
    ("a platform line of the user's own taken for a switched-off one of ours",
     'dir) && lap_named(t->l[i], "RDCULAPI")))) {', 'dir)))) {',
     "own: the user's platform line and comment in a block stay"),
    ('a switched-off line without its drive letter passed over',
     "|| (d[0] == '\\\\' && dir[0] && !stricmp(d, dir + 2))", '', 'own: a switched-off line without its drive letter'),
]


ENTRY_ALTERATIONS = [
    ("in the window the loaded driver's units counted twice",
     '        after = blocks - first - units;',
     '        after = blocks - first;',
     "Setup DOS: in the window, an update: the loaded driver's own units are counted once"),
    ("the units of a driver loaded after ours not counted",
     '        after = blocks - first - units;', '        after = 0;',
     'Setup DOS: an update: the units of a disk driver loaded after the driver are counted'),
    ("the units of fixed disks not kept beside the number set",
     'extra = fixed >= 0 ? fixed : units ? units - 1 : 0;', 'extra = 0;',
     'Setup DOS: an update that reserves more beside a fixed disk\'s unit and a later driver\'s'),
    ("a driver that does not answer taken as absent",
     '    if (loaded < 0 && blocks > 0)', '    if (0 && blocks > 0)',
     'Setup DOS: a driver that is there and does not answer: its units are counted once'),
    ('an update with block devices not known: none after ours',
     '        if (blocks < 0) {\r\n', '        if (0) {\r\n',
     'Setup DOS: an update, block devices not known: no letter'),
    ('block devices not known taken as none',
     'setup_cd_letter(blocks < 0 ? 26 : blocks, 0, last)', 'setup_cd_letter(blocks < 0 ? 0 : blocks, 0, last)',
     'Setup DOS: in the window, block devices not known: no letter'),
    ('every screen taken as shown by the lines',
     'return !stricmp(screen, "none") ? !has : has && !stricmp(was, screen);', 'return 1;',
     'own: whether the lines show the screen asked for'),
    ("the cameras taken as left out where the settings file is not text",
     'int off = had != INI_NOT_TEXT &&',
     'int off = 1 ||',
     "Setup DOS: a settings file that is not text: the cameras count as there"),
    ("a value the driver refuses taken as leaving the cameras out",
     'ini_number_value(t, "RdcUsbDosNoCamera", &v) && v == 1',
     'ini_number_value(t, "RdcUsbDosNoCamera", &v) && v != 0',
     "Setup DOS: a value the driver refuses leaves the cameras on"),
    ("the camera's item without the camera part",
     'if (camera && f[0] && exists(f))',
     'if (f[0] && exists(f))',
     "Setup's run: run again without the camera part: the group has no Camera"),
    ("Setup writes CONFIG.SYS on FreeDOS",
     '    if (freedos) {',
     '    if (0) {',
     "FreeDOS with both files takes FDCONFIG.SYS: Setup writes the file DOS reads"),
    ("a batch does not count what it leaves pending",
     '            st_tried(uni_st, wins[i].dir, WIN_TODO(win_pending(wins[i].dir)));',
     '            ;',
     "batch: a batch counts what it leaves pending"),
    # /W:dir beside the scan, the choice by the references deletion honours, a batch with
    # nothing it can change (record 0048, section 10.1)
    ("a group file that cannot be deleted not told with /K",
     '    if (!bad && !un_left)\r\n        return 0;',
     '    if (!bad)\r\n        return 0;',
     "group file record: a group file that cannot be deleted leaves the removal incomplete, with /K too"),
    ("/W: without the scan",
     '    win_scan();\r\n    uni_choose();',
     '    if (!win[0])\r\n        win_scan();\r\n    uni_choose();',
     "batch: /W: with a found installation pending: a batch, named, and not done"),
    ("/W: passes over the installations its scan finds",
     '    if (uni_only && !stricmp(uni_only, w->dir))\r\n        return;',
     '    if (uni_only)\r\n        return;',
     "batch: /W: reads the references of an installation its scan finds"),
    ("the lines a cleanup leaves not read before the choice",
     '        else\r\n            un_refs_left(cand[i].w.dir);',
     '',
     "batch: one whose driver a cleaned installation goes on naming takes no slot"),
    ("/W: does not make a batch for one found pending",
     '    if (todo + cand_more <= m)\r\n        return;\r\n    for (i = 0;',
     '    if (uni_only || todo + cand_more <= m)\r\n        return;\r\n    for (i = 0;',
     "batch: /W: with another found installation pending is a batch, that one counted once"),
    ("the choice before the references of the incomplete ones",
     '        if (uni_only || cand[i].state == WIN_FILES)\r\n            uni_scan(cand[i].w.dir);',
     '        if (uni_only)\r\n            uni_scan(cand[i].w.dir);\r\n        else if (cand[i].state == WIN_FILES)\r\n            ;',
     "batch: one whose drivers another installation names takes no slot, and is not cleaned"),
    ("the choice keeps one whose drivers another names",
     '    uni_again(NULL);\r\n',
     '',
     "batch: one whose drivers another installation names takes no slot, and is not cleaned"),
    ("another candidate's entry passed over for the group file",
     '            k = grp_named_by(cand[i].w.dir, file, 0);',
     '            k = 0;',
     "batch: a group file that another installation's PROGMAN.INI names is kept"),
    ("a recorded installation without WIN.INI taken as naming nothing",
     '        uni_unread = 1;\r\n        un_refs_all();\r\n    } else {\r\n        printf("%s is recorded',
     '    } else {\r\n        printf("%s is recorded',
     "batch: a recorded installation without WIN.INI holds the removal while its files are there"),
    ("a move counts an installation cleaned since",
     '        st_prune(old, win_pending);',
     '        ;',
     "preflight: a move does not count an installation cleaned since"),
    ("the lines that the installation of /W: keeps not counted for the others",
     '    if (uni_only && stricmp(uni_only, win) && comm_names_in(uni_only, NULL, win, 0))',
     '    if (0)',
     "batch: the installation of /W: and a startup file keep another's pair in the probe too"),
    ("a move back keeps the folder's older group record",
     '        st_unset(setup_st, STS_GROUPS, old->win[i]);',
     '        ;',
     "preflight: a move back takes out the folder's older group record"),
    ("a recorded installation without WIN.INI forgotten",
     '        (join(f, dir, "PROGMAN.INI") && comm_file_state(f))) {',
     '        0) {',
     "batch: a recorded installation without WIN.INI holds the removal while its files are there"),
    ("the plan counts the entry of one it cleans",
     '        if (un_plan && k < nwins)\r\n            continue;',
     '',
     "batch: one this run cleans keeps it only where its entry stays"),
    ("an installation that cannot be read taken as naming nothing",
     '        uni_unread = 1;\r\n        un_refs_all();\r\n    } else if',
     '        un_refs_all();\r\n    } else if',
     "batch: an installation that cannot be edited is named, and the removal is not done"),
    ("an installation that cannot be edited lets the removal end",
     '    uni_batch = uni_stuck > 0;\r\n    if (todo + cand_more <= m)\r\n        return;\r\n    for',
     '    if (todo + cand_more <= m)\r\n        return;\r\n    for',
     "batch: an installation that cannot be edited is named, and the removal is not done"),
    ("one that Setup never edits holds the removal",
     '    if (p < 0 && ours) {',
     '    if (p < 0) {',
     "batch: one that Setup never edits does not hold the removal"),
    ("more installations than the list holds lost",
     '    } else {\r\n        uni_unread = 1;\r\n        un_refs_all();\r\n    }\r\n}',
     '    }\r\n}',
     "batch: more installations than the list holds: every file one may name is kept"),
    ("a run that finishes a removal is never a batch",
     '    if (uni_batch) {\r\n        /* a batch changes only',
     '    if (uni_batch && !retry) {\r\n        /* a batch changes only',
     "batch: /W: with a removal to finish and another pending: a batch, the package and its note kept"),
    ("a batch writes no log",
     '    return dir[0] || !uni_batch || !st_curpath[0] ? dir : uni_stdir;',
     '    return dir;',
     "batch: a batch's log goes to the folder whose state it keeps"),
    ("a batch with nothing to change says nothing to remove",
     '        if (uni_batch) {\r\n            printf("\\nNothing can be removed by this run',
     '        if (0) {\r\n            printf("\\nNothing can be removed by this run',
     "batch: /W: with a found installation pending: a batch, named, and not done"),
    ("/Y asks for the Windows selection",
     "!win[0] && !allwin && !setup_yes && setup_console() && !win_choose()",
     "!win[0] && !allwin && setup_console() && !win_choose()",
     "unattended: /Y takes every installation found without asking"),
    ("/Y goes on with an incomplete Windows list",
     "            if (setup_yes) {\r\n                printf(\"More than",
     "            if (0) {\r\n                printf(\"More than",
     "unattended: /Y stops with exit code 4 on an incomplete Windows list, nothing changed"),
    ("/Y's stop on an incomplete list collapsed into 1",
     "                status = SETUP_STOPPED;",
     "                status = 1;",
     "unattended: /Y stops with exit code 4 on an incomplete Windows list, nothing changed"),
    ("the cut list offered without its line",
     '            printf("More than %d Windows installations were found: only the first %d are listed.\\n",\r\n'
     '                   MAXWIN, MAXWIN);\r\n',
     "",
     "unattended: without /Y the cut list is offered with a line saying it was cut"),
    ("/Q not read",
     "                ed_quiet = 1;",
     "                ed_quiet = 0;",
     "unattended: /Q leaves out Setup's routine lines"),
    ("/Q hides a failure",
     '            printf("Invalid setting: %s (%s)\\n", set_args[i], reason);',
     '            say("Invalid setting: %s (%s)\\n", set_args[i], reason);',
     "unattended: /Q still prints a failure"),
    ("the Windows test made before the arguments' settings",
     "    if (setup_validate_pairs())\r\n        goto start_done;\r\n    if (windows_running()) {\r\n"
     '        printf("Please exit Windows (or the task switcher) and run " INSTEXE " from DOS.\\n");\r\n'
     "        status = 2;\r\n        goto start_done;\r\n    }\r\n",
     "    if (windows_running()) {\r\n"
     '        printf("Please exit Windows (or the task switcher) and run " INSTEXE " from DOS.\\n");\r\n'
     "        status = 2;\r\n        goto start_done;\r\n    }\r\n"
     "    if (setup_validate_pairs())\r\n        goto start_done;\r\n",
     "unattended: a bad setting ends the run with 1 before the Windows test"),
    ("Setup omits the overfull communications INI notice",
     '        if (r != COMM_PREP_REPORTED)\r\n'
     '            printf("  %s is too long: left as it was\\n", path);\r\n',
     '',
     "Communications helper: overfull INI names the file left unchanged"),
    ("Setup succeeds when unreadable INI prevents SET",
     '    return bad || skipped;',
     '    return bad;',
     "Setup DOS: unreadable INI fails skipped SET and keeps O switches"),
    ("Setup omits the SET value it skipped",
     '            printf("  Skipped /SET:%s\\n", set_args[i]);',
     '            printf("  Skipped /SET\\n");',
     "Setup DOS: name both skipped SET values"),
    ("SET discards text before the equals sign",
     '                set_args[set_count++] = a + 5;',
     "                set_args[set_count++] = strchr(a + 5, '=') + 1;",
     "DOS INI: repeated SET includes a key without a switch and preserves its value"),
    ("main skips the communications source preflight",
     "        if (comm_mode) {\r\n            char driver[PMAX], helper[PMAX];",
     "        if (0 && comm_mode) {\r\n            char driver[PMAX], helper[PMAX];",
     "Communications entry: entry refuses a missing helper before recovery or package retirement"),
    ("main runs recovery before the Setup refusal",
     "    status = setup_check(cfg, fd, wins, nowin ? 0 : nwins, stdout);",
     "    recover();\r\n    status = setup_check(cfg, fd, wins, nowin ? 0 : nwins, stdout);",
     "/ALL at a console: main refuses before any write"),
    ("main loses the refusal exit code",
     "    if (!ready)\r\n        return status;",
     "    if (!ready)\r\n        return status == SETUP_CONFLICT ? 1 : status;",
     "/ALL at a console: main returns the expected exit code"),
    ("main prompts despite /ALL",
     "!win[0] && !allwin && !setup_yes && setup_console() && !win_choose()",
     "!win[0] && !setup_yes && setup_console() && !win_choose()",
     "/ALL at a console: main returns the expected exit code"),
    ("main prompts despite redirected input",
     "!win[0] && !allwin && !setup_yes && setup_console() && !win_choose()",
     "!win[0] && !allwin && !setup_yes && !win_choose()",
     "redirected input: main returns the expected exit code"),
    ("Windows discovery leaves DOS critical errors at their default action",
     "    _harderr(critical_error);\r\n    bootdrv = setup_start();",
     "    bootdrv = setup_start();",
     "/ALL at a console: Windows discovery fails silently on a critical error"),
    ("Setup startup leaves its INT 24h handler in place",
     "start_done:\r\n    _dos_setvect(0x24, previous);",
     "start_done:\r\n    (void)previous;",
     "early Setup exit: help restores INT 24h"),
    ("Setup startup restores INT 24h after recovery",
     "    _dos_setvect(0x24, previous);\r\n#ifdef RDC_SCREENS\r\n    if (scr_active())\r\n"
     "        scrd_hook_critical();\r\n#endif\r\n    if (!ready)\r\n        return status;\r\n"
     "    if (recover())",
     "    if (ready && recover()) {\r\n        status = 1;\r\n        ready = 0;\r\n    }\r\n"
     "    _dos_setvect(0x24, previous);\r\n#ifdef RDC_SCREENS\r\n    if (scr_active())\r\n"
     "        scrd_hook_critical();\r\n#endif\r\n    if (!ready)\r\n        return status;\r\n"
     "    if (0)",
     "clean /ALL: main restores INT 24h before recovery"),
    ("Setup skips FDCONFIG.SYS",
     "        r = setup_scan(fd, -1, &part, found);",
     "        r = 1;",
     "FDCONFIG.SYS conflict: correct Setup exit code"),
    ("Setup continues after a CONFIG.SYS read error",
     "    r = setup_read(cfg, -1, &part, found);\r\n    if (r < 0)\r\n        goto unread;",
     "    r = setup_read(cfg, -1, &part, found);",
     "unreadable CONFIG.SYS with clean FDCONFIG.SYS: correct Setup exit code"),
    ("Setup continues after an FDCONFIG.SYS read error",
     "        r = setup_scan(fd, -1, &part, found);\r\n        if (r < 0)\r\n            goto unread;",
     "        r = setup_scan(fd, -1, &part, found);",
     "unreadable FDCONFIG.SYS with clean CONFIG.SYS: correct Setup exit code"),
    ("only the first selected Windows is checked",
     "    for (i = 0; !part && i < count; i++) {",
     "    for (i = 0; !part && i < count && i < 1; i++) {",
     "mouse part: Setup exits with code 5"),
    ("the refusal code is collapsed into a generic error",
     "        return SETUP_CONFLICT;",
     "        return 1;",
     "plain WINUSB: Setup exits with code 5"),
    ("a conflict in a rollback file goes unchecked",
     "    for (i = 0; i < 3; i++) {\r\n        if (i == 0)",
     "    for (i = 0; i < 1; i++) {\r\n        if (i == 0)",
     "rollback CONFIG.SYS: Setup exits with code 5"),
    ("retained files block setup after executable cleanup",
     '           comm_file_state(path) == 0;',
     '           comm_file_state(path) == 0 && join(path, dir, SYSFILE) && comm_file_state(path) == 0;',
     'Windows communications driver: setup retires a final record after executable deletion with a driver retained'),
    ("the uninstaller entry ignores the saved keep decision",
     '    if (retry == UN_PACKAGE_KEEP)\r\n        keep = 1;',
     '    if (0)\r\n        keep = 1;',
     'Windows communications driver: retry without /K honors the saved keep decision'),
    ("the uninstaller entry ignores pending paths with /K",
     '    } else if (retry) {\r\n        if (cfg_nodir',
     '    } else if (retry && !keep) {\r\n        if (cfg_nodir',
     'Windows communications driver: /K retires the pending record and keeps the custom package'),
    ('the preflight made before recovery',
     '    if (recover())\r\n        return 1;\r\n    boot_target(cfg, "CONFIG.SYS", "FDCONFIG.SYS");\r\n    status = setup_preflight(dir, nowin);\r\n    if (status)\r\n        return status;\r\n',
     '    status = setup_preflight(dir, nowin);\r\n    if (status)\r\n        return status;\r\n    if (recover())\r\n        return 1;\r\n    boot_target(cfg, "CONFIG.SYS", "FDCONFIG.SYS");\r\n',
     'preflight: a newer state refuses with 6 after recovery, before any change'),
    ('the preflight skipped',
     '    status = setup_preflight(dir, nowin);\r\n    if (status)\r\n        return status;\r\n',
     '    status = 0 && setup_preflight(dir, nowin);\r\n    if (status)\r\n        return status;\r\n',
     'preflight: a damaged state refuses with 1'),
    ("the Windows list's limit not tested",
     '    if (setup_st->nwin + st_new_count(setup_st, add, n) > ST_MAXWIN) {',
     '    if (0 && setup_st->nwin + st_new_count(setup_st, add, n) > ST_MAXWIN) {',
     'preflight: a 17th recorded Windows refuses with 1, naming the recorded ones'),
    ('/NOWIN counts the Windows found',
     '    for (i = 0; !nowin && i < nwins; i++)\r\n        if (setup_records(&wins[i]))',
     '    for (i = 0; i < nwins; i++)\r\n        if (setup_records(&wins[i]))',
     'preflight: /NOWIN adds none, and goes ahead with the version set'),
    ('the version not set for the changes',
     '    setup_st->ver[1] = RDCU_PKG_V2;',
     '    setup_st->ver[1] = 9;',
     'preflight: /NOWIN adds none, and goes ahead with the version set'),
    ('a batch not made with more than 16 pending',
     '    if (todo + cand_more <= m)\r\n        return;\r\n    uni_batch = 1;',
     '    if (todo + cand_more <= m)\r\n        return;\r\n',
     'batch: more than 16 recorded and found: 16 cleaned, the recorded first, a batch'),
    ('a retained installation takes a slot',
     '    if (!WIN_TODO(p) || !ours) {',
     '    if (p <= 0 || !ours) {',
     'batch: a retained installation takes no slot'),
    ('an installation found twice takes two slots',
     '        if (!stricmp(cand[i].w.dir, w->dir))\r\n            return;',
     '        if (0)\r\n            return;',
     'batch: one with cleanup pending takes a slot, once'),
    ('an installation not cleaned not kept for its references',
     '    uni_other(dir);\r\n    uni_scan(dir);',
     '    uni_scan(dir);',
     'batch: an installation not cleaned is kept for its communications references'),
    ('an incomplete installation not named',
     '        if (win_pending(wins[i].dir) == WIN_FILES)',
     '        if (0)',
     'batch: an installation whose driver could not be deleted is named incomplete'),
    # record 0048, sections 10.4 and 10.6
    ("/WINVXD: taken after /O",
     "                    if (pkg_vxd_words(argv[i], NULL, 0, NULL) > 0) {",
     "                    if (0) {",
     "selector: /WINVXD: after /O is refused with exit code 1 before any change"),
    ("a CONFIG.SYS written not marked for the memory figure",
     "    cfg_wrote = config != NULL;",
     "    cfg_wrote = 0;",
     "Setup DOS: the move into the settings file leaves the selector on the line, quietly"),
    ("a CONFIG.SYS left as it was marked written",
     "    cfg_wrote = config != NULL;",
     "    cfg_wrote = 1;",
     "Setup DOS: a CONFIG.SYS left as it was is not counted as written"),
    ("switches that no line takes dropped without a word",
     "            if (opts && *skipws(tail))",
     "            if (0)",
     "Setup DOS: with no line written, a switch of /O that no setting takes is said"),
    ("a driver that no key names copied by a rerun",
     "    if (!drv_keyed(w, name) && !(",
     "    if (0 && !(",
     "Setup's run: a sound card put back by hand after /STD: a rerun leaves it"),
    # the question before the first change and the file of choices (design record 0053)
    ("NUL taken for a console",
     "(r.x.dx & 0x84) == 0x80;",
     "(r.x.dx & 0x80) == 0x80;",
     "Setup's run: nor with output to NUL"),
    ("the question asked with /Y",
     "    if (setup_yes || !setup_console() || !handle_console(1))\r\n        return 0;\r\n    printf(\"\\nSetup will",
     "    if (!setup_console() || !handle_console(1))\r\n        return 0;\r\n    printf(\"\\nSetup will",
     "Setup's run: with /Y it does not"),
    ("the answer N not heeded",
     '    if (ask("Continue"))\r\n        return 0;\r\n'
     '    printv(put_back ? "Nothing else changed.\\n" : "Nothing changed.\\n");\r\n    return 1;',
     '    ask("Continue");\r\n    return 0;',
     "Setup's run: N: nothing changed"),
    ("a file of choices that stays",
     "        if (remove(p)) {",
     "        if (0) {",
     "Setup's run: /CHOICES: not asked, and the file of choices is used once"),
    ("another version's choices taken",
     "strcmp(chosen->ver, RDCU_PKG_VERSION) || ",
     "",
     "Setup's run: the choices of another version"),
    ("another download's choices taken",
     " || stricmp(at, own)) {",
     ") {",
     "Setup's run: the choices of another download"),
    ("the installed version not compared",
     "    bad = i < 0 || strcmp(have, chosen->inst) || !found_there(at, chosen->at);",
     "    bad = i < 0 || !found_there(at, chosen->at);",
     "Setup's run: choices made when another version was installed"),
    ("a damaged record of what is installed taken",
     "    bad = i < 0 || strcmp(have, chosen->inst) || !found_there(at, chosen->at);",
     "    bad = strcmp(have, chosen->inst) || !found_there(at, chosen->at);",
     "Setup's run: a damaged record of what is installed"),
    ("a Windows of another kind taken",
     " || !chs_same_kind(&w, &chosen->win[i]);",
     ";",
     "Setup's run: a chosen Windows that is of another kind now"),
    ("a Windows that is gone taken",
     "        bad = !scan_probe(chosen->win[i].dir, &w) || !chs_same_kind(&w, &chosen->win[i]);",
     "        bad = 0;",
     "Setup's run: a chosen Windows that is not there"),
    ("the look for a group file with DOS's own handler",
     "    _harderr(critical_error);\r\n    win_scan();",
     "    win_scan();",
     "Setup's run: an empty A: in PATH: the look for a group file asks nothing, DOS's handler given back"),
    ("a maker's mouse driver taken away",
     '    else if (val[0] && stricmp(val, "mouse.drv"))',
     '    else if (0)',
     "Setup's run: enhanced mode: a maker's mouse driver is kept"),
    ('a serial mouse taken away',
     '    if (other_mouse())\r\n        r = 2;',
     '    if (0)\r\n        r = 2;',
     "Setup's run: enhanced mode: a serial mouse keeps its driver"),
    ('a driver named with a path taken away',
     '    else if (strpbrk(val, "\\\\/:"))\r\n        r = 3;',
     '    else if (0)\r\n        r = 3;',
     "Setup's run: enhanced mode: a path is kept under /STD too"),
    ('a saved mouse driver not counted as ours',
     'saved = ini_find(t, OWNSEC, "RdcUsbOldMouse", val) >= 0 ||',
     'saved = 0 ||',
     "Setup's run: enhanced mode: a saved mouse driver marks Windows for Workgroups as this package's"),
    ('the way out named with the 3.0 row closed',
     'warn(pkg_gate_30 ?',
     'warn(1 ?',
     "Windows 3.0 beside 3.1: the 3.0 row closed: no way named"),
    ('the way out not named with the 3.0 row open',
     'warn(pkg_gate_30 ?',
     'warn(0 ?',
     "Windows 3.0 beside 3.1: the 3.0 row open: the second startup configuration named"),
    ('a PS/2 device not asked',
     '    return !ps2 && com;',
     '    return com;',
     "mouse without a port touched: a PS/2 device of the BIOS: no serial mouse assumed"),
    ('a serial port not held against replacing',
     '    return !ps2 && com;',
     '    return 0;',
     "mouse without a port touched: nothing known and a serial port: the mouse may be there"),
    ("/STD takes a maker's [386Enh] mouse line's driver",
     '(mouse_named(w) == 3 || mouse_named(w) == 5)) {',
     '(mouse_named(w) == 3)) {',
     "Setup's run: enhanced mode: a maker's [386Enh] mouse line keeps the driver under /STD too"),
    ("a maker's [386Enh] mouse line not seen",
     '            maker = 1;',
     '            maker = 0;',
     "Setup's run: enhanced mode: a maker's mouse line in [386Enh] keeps the driver"),
    ('a mouse driver replaced beside a /NOVXD line',
     '    else if (enh_novxd || (enh_mask & 3) == 3)',
     '    else if (0)',
     "Setup's run: enhanced mode: a startup line with /NOVXD keeps the mouse driver"),
    ('one /NOVXD taken to every configuration',
     '            if (n_novxd[0] && n_novxd[1])',
     '            if (0)',
     "Setup DOS: one configuration's /NOVXD stays on its own line"),
    ("the space after the keyboard's switch left out",
     'int gap = o[0] != 0;',
     'int gap = 0;',
     'lapkeys: the record holds the switch and no more'),
]


def handoff_cases(source, path):
    host = SimpleNamespace(type_text=lambda *args: None, png_size=lambda pic: (640, 480))
    ns = {"__file__": str(path), "__name__": "instrun"}
    with patch.object(sys, "path", sys.path[:]), patch.dict(sys.modules, {"hostrun": host}):
        exec(compile(source, str(path), "exec"), ns)
    ns["time"] = SimpleNamespace(sleep=lambda secs: None)

    failures = []
    cases = [
        ("Windows did not exit", [False], True, [("prompt", "DOS handoff")]),
        ("uninstall did not finish", [True], False,
         [("prompt", "DOS handoff"), ("uninstall",)]),
        ("DOS prompt did not return", [True, False], True,
         [("prompt", "DOS handoff"), ("uninstall",), ("prompt", "DOS prompt after uninstall")]),
        ("DOS prompt returned", [True, True], True,
         [("prompt", "DOS handoff"), ("uninstall",), ("prompt", "DOS prompt after uninstall"), ("restart",)]),
    ]
    for name, readiness, uninstalled, expected in cases:
        calls = []
        prompts = iter(readiness)

        def idle(secs, label):
            calls.append(("prompt", label))
            return next(prompts, False)

        def cmd(text, expect, secs, label):
            calls.append(("uninstall",))
            return uninstalled

        def keys(*sequence):
            if sequence == ("ctrl", "alt", "delete"):
                calls.append(("restart",))

        inst = SimpleNamespace(
            a=SimpleNamespace(click_items=False, item_dos_handoff=True),
            start_windows=lambda label: True, program_run=lambda command: None,
            res={"checks": {}}, q=SimpleNamespace(keys=keys),
            idle=idle, cmd=cmd, png=lambda label: None)
        ns["Inst"].item_uninstall(inst)
        if calls != expected:
            failures.append(name)
    return failures


def check_handoff():
    path = Path(__file__).resolve().parents[1] / "dos-host" / "instrun.py"
    source = path.read_text(encoding="ascii")
    failures = handoff_cases(source, path)
    if failures:
        print("instalter: DOS handoff failed: " + ", ".join(failures))
        return 1
    old = '                if c["DOS prompt before the uninstall\'s restart"]:'
    if source.count(old) != 1:
        print("instalter: the DOS handoff alteration does not occur once")
        return 1
    failures = handoff_cases(source.replace(old, "                if True:"), path)
    if failures != ["DOS prompt did not return"]:
        print("instalter: the DOS handoff alteration did not fail the expected case")
        return 1
    print("instalter: DOS handoff passed; restarting without the prompt failed as it must")
    return 0


def read_map(path):
    try:
        data = path.read_text(encoding="ascii")
    except (OSError, UnicodeError) as exc:
        sys.exit("instalter: cannot read check map %s: %s" % (path, exc))
    lines = data.split("\n")
    if lines[-1] == "":
        lines.pop()
    trailer = re.fullmatch(r"#\tcomplete: ([0-9]+)", lines.pop()) if lines else None
    if trailer is None:
        sys.exit("instalter: check map %s must end with a completion trailer" % path)
    sections = {}
    for number, line in enumerate(lines, 1):
        section, tab, assertion = line.partition("\t")
        if not tab or not re.fullmatch(r"[a-z_]+", section):
            sys.exit("instalter: check map %s has an invalid check row on line %d"
                     % (path, number))
        sections.setdefault(assertion, set()).add(section)
    if (trailer[1].lstrip("0") or "0") != str(len(lines)):
        sys.exit("instalter: check map %s has %d check rows but the trailer says %s"
                 % (path, len(lines), trailer[1]))
    return sections


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--src", required=True)
    ap.add_argument("--fixtures", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--map", type=Path, help="reuse a check map from a clean run")
    ap.add_argument("--full", action="store_true", help="run every copy over the whole program")
    ap.add_argument("--part", help="K/N: only the K-th of N equal parts of the list")
    altpar.add_arguments(ap)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    base = Path(a.work) / "base"
    full = a.full or os.environ.get("DOSJ_ALTER_FULL") == "1"
    if not full and a.map is not None:
        resolved_map = a.map.resolve()
        resolved_base = base.resolve()
        if resolved_map == resolved_base or resolved_base in resolved_map.parents:
            sys.exit("instalter: --map must be outside WORK/base (%s)" % resolved_base)
    a.fixtures = os.path.abspath(a.fixtures)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("instalter: no compile command")
    editor = Path(a.src)
    entry = editor.with_name("rdcusetu.c")
    editor_text = editor.read_bytes().decode("ascii")
    entry_text = entry.read_bytes().decode("ascii")
    alterations = ([(editor, editor_text, change) for change in ALTERATIONS] +
                   [(entry, entry_text, change) for change in ENTRY_ALTERATIONS])
    if os.name != "nt":
        # insttest has Setup's run on the NT host only; no copy judged by it can fail here
        alterations = [a3 for a3 in alterations if not a3[2][3].startswith("Setup's run:")]
    # before anything is built: the longest of the folders the program is run in (run_one, time_base,
    # run_base)
    longest = os.path.join(a.work, "a" + "0" * max(2, len(str(len(alterations)))), "run")
    if os.name == "nt" and len(longest) > RUNDIR_MAX:
        sys.exit("instalter: the work folder's path is too long: a copy's run folder %s is %d characters, "
                 "at most %d; give a --work of at most %d characters" %
                 (longest, len(longest), RUNDIR_MAX, RUNDIR_MAX - len(longest) + len(a.work)))
    handoff_bad = check_handoff()
    jobs = altpar.jobs_from(a)
    built = []

    def compile_cmd(src, exe):
        return [x.replace("{src}", str(src)).replace("{exe}", str(exe)) for x in cmd]

    def run_model(d, exe, run, options):
        log = Path(d) / "out.txt"
        with log.open("wb") as f:
            rc = altpar.call([exe, a.fixtures, run, *options], stdout=f,
                             stderr=subprocess.STDOUT, cwd=d, timeout=limit)
        return rc, log.read_text(encoding="ascii", errors="replace").splitlines()

    def clean_failure(d, exe, run, options):
        try:
            rc, lines = run_model(d, exe, run, options)
        except (OSError, subprocess.TimeoutExpired) as exc:
            return str(exc)
        last = lines[-1] if lines else ""
        if rc == 0 and re.fullmatch(r"insttest: [0-9]+ checks, 0 failures", last):
            return None
        failures = [line for line in lines[:-1] if line.startswith("FAIL:")]
        return "exit %d, %s" % (rc, "; ".join(failures + [last or "no output"]))

    part, parts = 1, 1
    if a.part is not None:
        m = re.fullmatch(r"([0-9]+)/([0-9]+)", a.part)
        if not m or not 1 <= int(m.group(1)) <= int(m.group(2)):
            sys.exit("instalter: --part takes K/N with K from 1 to N")
        part, parts = int(m.group(1)), int(m.group(2))
        if os.name != "nt":
            # the list is shorter here: its parts would not meet those of an NT host
            sys.exit("instalter: --part is for the NT host, which has the whole list")
    if parts > len(alterations):
        sys.exit("instalter: --part has more parts than the list has copies")
    first = (part - 1) * len(alterations) // parts
    last = part * len(alterations) // parts
    limit = PROGRAM_TIMEOUT     # raised below once the unaltered program's time is known

    def run_workers(worker, items, workers):
        rcs = altpar.run_ordered(worker, items, workers,
                                 copy_timeout=max(COPY_TIMEOUT, limit + COPY_TIMEOUT - PROGRAM_TIMEOUT))
        if rcs is None:
            sys.exit(130)
        return rcs

    copy_sections = [""] * len(alterations)
    if not full:
        base_exe = base / "insttest.exe"
        map_path = a.map if a.map is not None else base / "checks.map"

        def build_base(_):
            base.mkdir(parents=True, exist_ok=True)
            try:
                r = altpar.run(compile_cmd(editor.resolve(), base_exe), stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, cwd=base, timeout=PROGRAM_TIMEOUT)
            except (OSError, subprocess.TimeoutExpired) as exc:
                print("instalter: the unaltered build failed: %s" % exc)
                return 1
            if r.returncode != 0:
                print("instalter: the unaltered build failed:\n%s" %
                      r.stdout.decode("ascii", "replace"))
                return 1
            return 0

        def run_base(_):
            run = base / "run"
            run.mkdir(exist_ok=True)
            failure = clean_failure(base, base_exe, run, ["--map", map_path])
            if failure is not None:
                print("instalter: the unaltered program failed: %s" % failure)
                return 1
            return 0

        if a.map is None:
            if any(run_workers(build_base, [None], 1)):
                sys.exit(1)
            limit = 8 * PROGRAM_TIMEOUT     # this whole run too may be slow on a loaded host
            if any(run_workers(run_base, [None], 1)):
                sys.exit(1)
        mapped = read_map(map_path)
        copy_sections = [",".join(sorted(mapped.get(change[3], ())))
                         for _, _, change in alterations]
        section_sets = sorted(set(copy_sections) - {""})

        def check_sections(item):
            n, sections = item
            d = base / ("o%d" % n)
            try:
                if d.exists():
                    shutil.rmtree(d)
                d.mkdir()
            except OSError as exc:
                failure = str(exc)
            else:
                failure = clean_failure(d, base_exe, d, ["--only", sections])
            if failure is None:
                return 0
            print("instalter: sections %s fail alone in the unaltered program; "
                  "their copies run the whole program" % sections)
            print("instalter: %s" % failure)
            return 1

        if section_sets:
            if a.map is not None and any(run_workers(build_base, [None], 1)):
                sys.exit(1)
            results = run_workers(check_sections, enumerate(section_sets), jobs)
            failed_sets = {sections for sections, rc in zip(section_sets, results) if rc}
            copy_sections = [sections if sections not in failed_sets else ""
                             for sections in copy_sections]

    over_sections = sum(bool(sections) for sections in copy_sections)
    print("instalter: %d copies over sections; %d whole-program" %
          (over_sections, len(alterations) - over_sections), flush=True)

    def build(item):
        n, (source, text, (what, old, new, assertion)) = item
        if text.count(old) != 1:
            print("instalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), source))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        run = os.path.join(d, "run")
        if os.path.exists(d):
            shutil.rmtree(d)        # an earlier run's files must not decide this one
        os.makedirs(run, exist_ok=True)
        src = Path(d) / source.name
        src.write_bytes(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "insttest.exe" if os.name == "nt" else "insttest")
        editor_path = src if source == editor else editor.resolve()
        c = compile_cmd(editor_path, exe)
        if source == entry:
            # Compile the test beside the altered entry that it includes.
            test_arg = next(i for i, arg in enumerate(c) if Path(arg).name == "insttest.c")
            test = Path(d) / "insttest.c"
            test.write_bytes(Path(c[test_arg]).read_bytes())
            c[test_arg] = str(test)
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d,
                       timeout=PROGRAM_TIMEOUT)
        if r.returncode != 0:
            print("instalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        built.append((n, what, assertion, d, exe, run))
        return 0

    def run_one(b):
        n, what, assertion, d, exe, run = b
        sections = copy_sections[n - 1]
        options = ["--only", sections] if sections else []
        suffix = " [sections: %s]" % sections if sections else " [whole program]"
        try:
            rc, lines = run_model(d, exe, run, options)
        except subprocess.TimeoutExpired:
            # a program stopped by the limit has proved nothing about its copy
            print("instalter: %d (%s): not judged, stopped after %d s%s" %
                  (n, what, altpar.scaled_timeout(limit), suffix))
            return 2
        expected = "FAIL: " + assertion
        if (rc != 1 or expected not in lines or not lines or
                not re.fullmatch(r"insttest: [0-9]+ checks, [1-9][0-9]* failures", lines[-1])):
            failures = [line for line in lines if line.startswith("FAIL:")]
            print("instalter: %d (%s): expected %s, got exit %d and %s%s" %
                  (n, what, expected, rc, ", ".join(failures) or "no failed assertions", suffix))
            return 1
        print("instalter: %d (%s): failed as it must, %s%s" % (n, what, expected, suffix))
        return 0

    # each copy's limit: five times what the unaltered program takes whole on this host
    def time_base(_):
        base.mkdir(parents=True, exist_ok=True)
        exe = base / ("timed.exe" if os.name == "nt" else "timed")
        r = altpar.run(compile_cmd(editor.resolve(), exe), stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, cwd=base, timeout=PROGRAM_TIMEOUT)
        if r.returncode != 0:
            print("instalter: the unaltered build failed:\n%s" % r.stdout.decode("ascii", "replace"))
            return 1
        # a folder as long as a copy's run folder: the program fails in a folder path near 100
        # characters, and a path too long must fail here, not inside a copy's result
        run = Path(a.work) / ("a" + "0" * max(2, len(str(len(alterations))))) / "run"
        run.mkdir(parents=True, exist_ok=True)
        start = time.monotonic()
        failure = clean_failure(base, exe, run, [])
        taken.append(time.monotonic() - start)
        if failure is not None:
            print("instalter: the unaltered program failed: %s" % failure)
            return 1
        return 0

    taken = []
    limit = 8 * PROGRAM_TIMEOUT     # the timing run's own, so that a slow host still gets its figure
    if any(run_workers(time_base, [None], 1)):
        sys.exit(1)
    limit = max(PROGRAM_TIMEOUT, int(5 * taken[0]) + 1)
    print("instalter: the unaltered program takes %d s here; a copy is stopped after %d s" %
          (taken[0], altpar.scaled_timeout(limit)))

    # the builds, then the runs, each over up to --jobs workers; output in the copies' order
    chosen = list(enumerate(alterations, 1))[first:last]
    rcs = run_workers(build, chosen, jobs)
    bad = sum(1 for r in rcs if r)
    runs = run_workers(run_one, sorted(built), jobs)
    bad += sum(1 for r in runs if r == 1)
    unjudged = sum(1 for r in runs if r == 2)
    if parts > 1:
        listed = hashlib.sha256(repr([(source.name, change) for source, _, change in alterations]
                                     ).encode("utf-8")).hexdigest()[:16]
        print("instalter: part %d of %d: copies %d to %d of %d, list %s" %
              (part, parts, first + 1, last, len(alterations), listed))
    print("instalter: %d altered copies, %d not failed as they must, %d not judged" %
          (len(chosen), bad, unjudged))
    sys.exit(1 if bad or unjudged or handoff_bad else 0)


if __name__ == "__main__":
    main()
