# 0050 - The settings file of the DOS driver, RDCUSBD.INI

Status: proposed, for the maintainers. Every user-visible string and name in
the record's names (the file, its backup, `/NOINI`, `/SET`) are approved; its log and message strings are DRAFT, for one approval pass before release. Roadmap task: the DOS driver's
settings (record 0002, sections 4.10 and 4.47; record 0048, section 1.4).

## 1. What it decides

The maintainers decided: RDCUDOS.SYS reads an optional settings file,
`RDCUSBD.INI`, beside the driver, once at INIT. The parser lives in INIT code
and is discarded, so it costs no resident byte. The file uses the same
`RdcUsb...` setting names as the registry of rdc-usb-windows, so the user
documents can be shared. The switches on the `DEVICE=` line keep working and
override the file. DOS Setup writes the file. The reasons: the driver has 33
switches already, some DOS versions cut a long `CONFIG.SYS` line short, and
the core settings that have no switch were stuck at the core's defaults.

The file that ships is itself the commented sample (section 11): every
setting present, commented out, with its default, range and explanation.

This record supersedes the sentence "No DOS settings INI is needed" in
record 0048, section 3.1, and extends section 1.4's table with one row.

## 2. What it rests on

- The settings reach the cores through the contract's table, which every
  controller is given at its start (`src/dos/rdcusvc.c`, `rdcu_svc_settings`),
  and the class side asks by name through `OsGetConfig` (`src/dos/rdcuos.c`).
  Both are filled from the one place the DOS host keeps its values.
- The mixer file `RDCUSND.VOL` is read at INIT by `rdcu_sett_load`
  (`src/dos/rdcuinit.inc`) into a buffer of the INIT part, with the path made
  absolute (record 0035, sections 5 and 13.8). This record reuses that
  routine's path and read, so the file I/O is the one already read on
  MS-DOS and FreeDOS.
- The hand-over to Windows 3.x enhanced mode snapshots the same table
  (`snapshot_settings`, `src/dos/rdcuapid.c`) and the VxD checks it
  (`valid_settings`, `src/vxd/rdcuvxd.c`).
- The setting names and meanings of rdc-usb-windows (`docs/using/settings.md`
  there) and rdc-usb-core's contract table (`src/include/rdcuhost.h`).
- Another lane makes the hand-over's settings count follow `RDCU_SET_COUNT`
  and gives the new entry 9, `RdcUsbIsoQueueMs`, the DOS value 320. This
  record's tables are generic over the count so that lane's change and this
  one meet in the table and do not collide (section 9).

## 3. Where the file is found

Proposal: the file is `RDCUSBD.INI` in the directory of the driver's own
`DEVICE=` path, made absolute as `rdcu_sett_load` makes `RDCUSND.VOL`'s path
(the drive, the current directory of that drive, the 128-byte path bound).
Nothing else is searched.

Not proposed: a fallback to the boot drive's root. Reasons: Setup puts the
file beside the driver, so every installed system has it there; a root file
left by another install would change a system's settings with nothing in
`CONFIG.SYS` to show it; and the DOS version differences in what "the boot
drive" is (a USB boot disk the BIOS serves, a RAM disk, a FreeDOS chain)
would add cases for no user. A user who loads the driver from elsewhere puts
the file beside it. The log names the path it tried and the result (section
8), so a misplaced file is found at once.

Switch `/NOINI`: the file is not read. For finding whether a file
causes a problem, and for a system whose file is damaged.

## 4. The format

INI text, as `RDCUSND.VOL`'s (record 0035, section 5), ASCII, lines ended by
CR LF or LF alone. A Ctrl+Z (1Ah) ends the text. A UTF-8 byte order mark at
the start is skipped.

```
[RdcUsb]
RdcUsbXhciCommandTimeoutMs=8000
RdcUsbDosPointerSpeed=150
; a comment
RdcUsbDosReserveDrives = 0x4    # also a comment
```

- **Section.** The settings are in `[RdcUsb]`, the name case-insensitive.
  Any other section is skipped to the next section line without a message;
  its keys are not settings. A key
  before any section header is logged and ignored.
- **Key and value.** `name=value`; blanks around the name, around `=` and at
  the end of the value are dropped. Names are case-insensitive. The value
  is decimal (`150`) or hexadecimal with a `0x` prefix (`0x96`), or, for the
  controller lists, the text the switch takes (section 6). A flag's value is
  `0` or `1`; a flag given as `0` is logged, "flags are on-only; 0 has no
  effect".
- **Comments.** A line whose first non-blank character is `;` or `#` is a
  comment. A `;` or `#` that follows a blank after the value starts a
  trailing comment (no value contains a blank followed by either). A key
  with no value (`name=`) is logged and ignored.
- **Size limits.** The file is read streamed (section 10), so there is no
  limit on its size that could drop a line the template or Setup wrote (the
  shipped file holds every key with its comment block and is larger than the
  old 8 KB buffer would hold). A budget of 64 KB is stated as a sanity
  bound: past it the read stops at the last complete line and the log says
  so. The generator fails if the template exceeds 32 KB. A line longer than
  255 characters is logged and skipped. A key longer than 40 characters is
  unknown. The accepted keys are counted as distinct keys: a later duplicate
  of a key replaces the earlier (the last wins, as with switches) and the log
  line names it. The table that holds them has one slot for each row of the
  key table, and the generator asserts that (a fully uncommented file never
  loses a key as the contract grows). A number of more than 32 bits, or a
  hexadecimal value past 0xFFFFFFFF, is not a number (the default is used and
  logged).
- **Empty or unreadable.** An empty file is no error. A file that opens but
  cannot be read is logged and treated as absent.

## 5. Precedence

Switch over file over default, for every setting:

1. The core's or the host's default.
2. The file's value, where the key is present and valid.
3. The switch's value, where the switch is on the line.

Mechanism, single and shared. The INIT validator (section 10) checks every
file value against the key table's bounds, logs a value out of range or
malformed, and emits only a canonical in-range decimal number (a hexadecimal
value converted, an out-of-range one replaced by the nearer bound or dropped
for the default, as the key's row says). The switch parsers therefore never
see a file value they would read differently from the user's intent (their
quirks, such as `/R:` reading two digits, never touch the file). The bounds
are generated from the key table and used by the validator and by
`parse_cmdline` and `rdcu_switches` alike, so no range is written twice
(section 11).

- A key that has a switch (`/R:n`, `/SPEED:n`, `/POOL:n`, `/HC:list`, `/NOHID`
  and the rest) becomes the same internal switch text, given to the one
  switch parser (`parse_cmdline`, `rdcu_switches`) **before** the real
  command line, so that the switches' "last value wins" rule is the file's
  too and the command line, parsed after, overrides. The shell needs these
  values before the image exists (`/POOL`, `/R` and the controller lists are
  read before the extended memory pool is taken).
- A key with no switch (`RdcUsbUsb3Hubs`, `RdcUsbVendorConfig`,
  `RdcUsbIsoQueueMs`, the class side's names and so on) is validated the
  same way and left in a table of (identifier, value, line) rows that the
  shell gives the image with the other INIT parameters (sections 8 and 9 give
  what the image does with it).
- `RdcUsbDebugLevel` has a switch for the level 3 only, so a file level is
  applied at the image's init entry through the same path as
  `rdcu_api_setopt(RDCU_OPT_DEBUG)` (`UsbDebugLevel`, `RdcuClUtLevel`,
  `rdcu_blk_debug`), which is where the hand-over block's `log_level` comes
  from. `/D` stays above the file: `rdcu_svc_settings` is reordered (or
  records the level's source) so that a file level does not take the place
  of `/D`'s 3, and an `RDCU_FN_SETOPT` call after INIT stays above both.

A flag in the file (`RdcUsbDosNoHid=1`) is on-only, as the switch is: a
switch cannot say "off". To turn a flag off that the file sets, edit the
file, or load once with `/NOINI`. The user document says so.

## 5.1 A setting that is not specified takes the default

Decided (maintainers). A setting that is not specified takes the default of
the core or the driver, in every case: a missing `RDCUSBD.INI`, `/NOINI`, a
commented-out line, an absent key, and a key whose value is invalid. No
other source supplies a value. The consequence that is tested: the shipped
file left untouched (every setting commented out) gives the same settings
log, line for line, as no file at all, apart from the one line that names the
file read. The user document states the rule in these words in its first
section.

## 6. Which settings are accepted

One table, `src/dos/rdcusb-keys.txt`, lists every accepted key: its name, its
kind (flag, number, list), range, default, the switch that gives the same
setting (or none), the contract identifier (or none), the document section
and a one-line explanation. Everything below is generated from it
(section 11).

Accepted:

1. **The contract settings the host reads.** Their defaults and ranges are
   taken by the generator from the pinned core's `rdcuhost.h`
   (`RDCU_SET_*_DEFAULT`), never restated in the key table; the DOS value
   320 of `RdcUsbIsoQueueMs` is taken from the constant of the lane that sets
   it:
   `RdcUsbXhciCommandTimeoutMs` (`/XHCITO:n`), `RdcUsbOhciOutPackets` (a test
   setting; documented as such), `RdcUsbDebugLevel` (`/D` is 3),
   `RdcUsbHubMultiTt` (`/MULTITT`), `RdcUsbUsb3Hubs`, `RdcUsbVendorConfig`,
   `RdcUsbIsoQueueMs`, and the entries the core adds (the table has one row
   for each `RDCU_SET_` identifier; a core setting the key table lacks makes
   the key check fail the build, section 11). `RdcUsbMaxPciBus` and
   `RdcUsbAmdSmbusRev` are **not** keys: this host answers them and the
   VxD's check requires the answer (rdc-usb-windows documents them the same
   way, "answered for the embedded core, not read from the registry"). They
   are in the generator's "answered, not read" list; a file that has them gets
   a log line, "answered by the driver, ignored".
2. **The host-answered names** the class side and the cores ask by name:
   `RdcUsbDisableControllers` (the bit values rdc-usb-windows documents: 1
   UHCI, 2 OHCI, 4 EHCI, 8 xHCI, which is the `/NOUHCI` to `/NOXHCI` set),
   `RdcUsbUseInterrupts` (`/IRQ`), `RdcUsbSerialRxTransfers`,
   `RdcUsbSerialRxSize`.
3. **The DOS host's own**, all with the prefix `RdcUsbDos`, one for each
   switch that has no registry equivalent: `RdcUsbDosReserveDrives` (`/R`),
   `RdcUsbDosPointerSpeed` (`/SPEED`), `RdcUsbDosPoolKB` (`/POOL`),
   `RdcUsbDosXferPoolKB` (`/XFERPOOL`), `RdcUsbDosComBase` (`/COM:n`),
   `RdcUsbDosControllers` (`/HC:`), `RdcUsbDosSkipControllers` (`/NOHC:`),
   `RdcUsbDosNoHid`, `RdcUsbDosNoKbc`, `RdcUsbDosNoMsc`, `RdcUsbDosNoSerial`,
   `RdcUsbDosNoRoute`, `RdcUsbDosNoTb`, `RdcUsbDosNoTbPcie`,
   `RdcUsbDosNoTbUsb`, `RdcUsbDosPciHotplug`, `RdcUsbDosNoRtcCheck`,
   `RdcUsbDosRtc` (0 off, 1 `/RTC`, 2 `/RTC:C`), `RdcUsbDosWinVxd` (0, 30 or
   31), `RdcUsbDosNoVxd`, `RdcUsbDosWin`, `RdcUsbDosQuiet`,
   `RdcUsbDosVerbose`, `RdcUsbDosLogCom1`, `RdcUsbDosLogScreen`. The final
   list is taken from the switch parsers by the check of section 11, which
   fails when a switch has neither a key nor an entry in the "no key" list
   (`/NOINI` is the one switch with no key, decided by the maintainers).
4. **Unknown keys** are logged and ignored (section 7), never an error.
   That includes the keys of the Windows registry this driver does not read.
5. **Names.** `RdcUsbHubMultiTt`, `RdcUsbUsb3Hubs`, `RdcUsbVendorConfig`,
   `RdcUsbXhciCommandTimeoutMs`, `RdcUsbDisableControllers` and the
   `RdcUsbOhciOutPackets` test key are names rdc-usb-windows documents. Its
   user-facing log setting is `RdcUsbLogVerbosity`, on a different scale;
   `RdcUsbDebugLevel` (the contract's name), `RdcUsbUseInterrupts`,
   `RdcUsbSerialRxTransfers` and `RdcUsbSerialRxSize` are contract or class
   names that this driver's document alone describes, and shared
   descriptions are not claimed for them.
6. `/NOINI` and the keys of the file cannot be combined: no key controls
   whether the file is read.

The `/WIN`, `/WINVXD` and `/NOVXD` keys follow the switches' rules from the
command line, but a file value never makes INIT refuse to load a system
that loaded without the file (section 7).

## 7. Validation and errors

- **Out of range.** A switch-backed key takes the switch's rule (clamped to
  the nearest bound for `/SPEED` and `/POOL`, default for `/XHCITO`); a key
  with no switch takes its row's range and, out of it, the default. Both
  are logged with the value used.
- **Not a number, or a bad list.** The key is ignored, the default used,
  logged. For a controller list the switch parser's rules apply (at most
  sixteen locations, 95 characters).
- **Unknown key.** Logged, ignored.
- **A file the driver cannot make sense of** (binary bytes, no `[RdcUsb]`
  header at all): the lines that read are used, the others logged.

Every message names the file's line number. Draft texts (console and log):

- `RDCUSBD.INI line 7: RdcUsbDosPointerSpeed=900 is outside 25 to 400, 400 used`
- `RDCUSBD.INI line 9: RdcUsbDosPointerSped is not a setting, ignored`
- `RDCUSBD.INI line 12: no number in RdcUsbDosPoolKB, the default is used`
- `RDCUSBD.INI is longer than 65536 bytes, the rest is not read`

Errors reach the console during INIT unless `/Q` is given (with the driver's
other INIT messages, record 0002, section 4.10) and reach the log in every
case.

- **A file value that would refuse INIT.** A malformed `/WINVXD` selector
  sets the target to 255 and a later switch cannot clear it, and `/WIN`
  under `DEVICEHIGH` is refused. A file persists across boots, so the
  validator checks the enumerations before it writes any text
  (`RdcUsbDosWinVxd` 0, 30 or 31; `RdcUsbDosRtc` 0, 1 or 2) and drops a value
  that would refuse INIT (`RdcUsbDosWin=1` while loaded high, or with
  `RdcUsbDosNoVxd`, or without a selector) with a log line, the default used.
  The command line's own selector keeps today's rule: a malformed `/WINVXD`
  or `/WIN` while loaded high is refused as it is now.

If a file pool does not fit the window or cannot be allocated, INIT reports
the refusal and uses the normal pool, with one allocation retry after any
acquired block is released. Explicit pool switches retain their existing
allocation rules.

## 8. The log: one line for each setting, with its source

`OsGetConfig`'s line (`src/dos/rdcuos.c`) gains the source:

```
dos: setting RdcUsbXhciCommandTimeoutMs = 8000 (the file, line 3)
dos: setting RdcUsbHubMultiTt = 1 (the switch /MULTITT)
dos: setting RdcUsbUsb3Hubs = 1 (the core's default)
```

The values, their sources and a generated name-to-identifier map are
copied by the image's init entry into the image's own memory (XMS), because
`OsGetConfig` is asked after INIT, by the class side and for devices attached
later, and logs the source on its first ask, and the INIT part with its
tables is gone by then. This is no conventional-memory resident cost. The
same line is written for the settings the shell and the table read
directly (the shell's own settings are logged when the image's init entry
receives the result list from the INIT routine: one row of
(identifier, source, line) for each row of the key table, in the INIT part
until the image's init entry copies it). A first line says
which file was read:

```
dos: settings file C:\RDCU\RDCUSBD.INI: 11 settings, 1 error (1 shown, 0 omitted)
dos: settings file C:\RDCU\RDCUSBD.INI: not found
dos: settings file not read (/NOINI)
```

DRAFT texts. `RDCUTRDO /L` shows them with the rest of the log. The line of
a setting that comes from both the file and a switch names the switch and
adds `(the file's value n is overridden)`.

The version 2 INIT block has a count of omitted diagnostics. Each message
carries the offered numeric value when available and a bounded spelling for
unknown and answered keys. An override preserves the offered file value
alongside the effective row value. The image summary reports the retained
and omitted counts even with `/Q`.

## 9. The hand-over to the enhanced-mode VxD and Windows

The values are merged once, in `rdcu_svc_settings`, which is the one place
both the controller starts and `snapshot_settings` read. The VxD therefore
gets the merged table in the hand-over block with no change to its layout,
and no file read in Windows. The VxD's consistency tests hold:
`HUB_MULTI_TT` equals the ownership bit because a file's `RdcUsbHubMultiTt`
becomes `/MULTITT`; `DEBUG_LEVEL` equals the block's `log_level` because a
file level goes through the `rdcu_api_setopt(RDCU_OPT_DEBUG)` path that
`log_level` is read from (section 5), with `/D` above the file;
`MAX_PCI_BUS` equals the last bus because it is not a file key. A file edited
during a Windows session takes effect at the next DOS start; the VxD reads
nothing of it.

The table count is generic (`RDCU_SET_COUNT`; the lane that makes the
hand-over's count generic and sets `RdcUsbIsoQueueMs` to 320 owns the
compile-time assertions). This record's key table has a row for each
identifier and the key check fails when a row is missing; the file's value
for `RdcUsbIsoQueueMs` is accepted within the core's range and defaults to
the host's 320. Coordination is through the lead: this change is built on
the branch that holds that lane's count change, or after it, and does not
duplicate its assertions. This is decided (section 14).

Windows 9x and the platform drivers do not read this file; their settings
live in the registry.

## 10. File I/O at INIT

The order of INIT. Today `rdcu_sett_load` runs after `load_core` and
`setup_pm`; `/POOL`, `/R` and the controller lists are needed before
`load_core`; its path comes from `pathbuf`, which `parse_cmdline` overwrites
with the core's name; `settbuf` holds the s14 code template across
`load_core`; and `parse_cmdline` and `rdcu_switches` read only the far
pointer `[cmdline]`, treating the first token as the driver path. The order
is therefore:

1. Copy the driver's path from the real line.
2. Pre-scan the real line for `/NOINI` and `/Q`, so the file is skipped on
   `/NOINI` and its errors respect `/Q`.
3. Build the file's absolute path (the path part of `rdcu_sett_load`,
   factored out so both files use it).
4. Read and validate the file, before the s14 copy, through a window of its
   own, into the synthetic text buffer and the (identifier, value, line)
   table. Each has its own INIT buffer, not `settbuf`; the synthetic text is
   bounded by the key table (at most one entry per key, lists up to 95
   characters).
5. Run the option loop of `parse_cmdline` and `rdcu_switches`, each changed
   to take a far pointer, over the synthetic text, then over the real line.
6. `rdcu_sett_load` reads `RDCUSND.VOL` as today, after `load_core`.

The read streams: repeated 3Fh into a fixed window, the complete lines
parsed, the partial last line carried to the next window (the 255-character
line bound sizes the carry). The INIT part grows by the parser's code, the
window and the two tables (an estimate of 2 to 3 KB); INIT code and data are
discarded with the INIT part, with no resident byte.

- Calls: open (3Dh, read only, the same share mode `RDCUSND.VOL` uses),
  read (3Fh) into the window, close (3Eh). No file call after INIT. No
  INT 24h hook is added; the directory is the one DOS has just loaded the
  driver from, so the exposure equals `load_core`'s. The compatibility-mode
  open needs no SHARE, and FILES= is processed before DEVICE=.
- **MS-DOS 5.0 to 6.22, 7.x, FreeDOS**: the calls are the ones `RDCUSND.VOL`
  already makes in a device's INIT on these systems. The first reading
  repeats them for `RDCUSBD.INI` on each; the model host test (section 12)
  answers them.
- **DEVICEHIGH.** The buffer is the driver's own, in the INIT part, whatever
  upper memory the load leaves; the INIT part is the driver's file size at
  load, so the buffer already counts toward the upper memory block that
  `DEVICEHIGH` needs. The window and the parser's code add to it by the
  estimate above and the build's size check (record 0048,
  section 6.2) reports the new figure.
- **USB boot disk.** The file is read through DOS before the driver takes
  any controller from the BIOS, so a BIOS-served boot disk still serves the
  read. The read happens in step 4 above, before the controllers' start. If the disk is not readable, the file is absent and the
  log says so.
- **Failure of any call** (error flag, a short count) is "not found" or
  "not read"; the driver loads with the switches and the defaults.
- The path of the file is not given to the writers (the driver never writes
  it); Setup (section 12) writes it.

## 11. The shipped file is the sample, and the single source

Decided (maintainers): there is no separate sample. The file Setup ships is
`RDCUSBD.INI` itself, with every setting present but commented out; the
driver ignores comments, so a freshly installed file changes nothing until a
line is uncommented.

- **Comment syntax the parser skips.** `;` or `#` as the first non-blank
  character of a line; and a trailing `;` or `#` after a blank that follows
  the value (section 4). Blank lines are skipped.
- **Content.** A `[RdcUsb]` header and, for every key of the table, in the
  table's order and grouped as the user document is: a comment block with
  the explanation, the range and the default, and the key commented out with
  its default value:

  ```
  ; The xHCI command timeout in milliseconds, 1000 to 60000.
  ; Default 5000. Same as the switch /XHCITO:n.
  ;RdcUsbXhciCommandTimeoutMs=5000
  ```

  To set a value the user removes the `;` and changes the number.
- **Generated, with a check.** `scripts/gen-ini-template.py` writes from
  `src/dos/rdcusb-keys.txt`: the shipped `RDCUSBD.INI` template, the key
  table the INIT routine includes (`src/dos/rdcuikey.inc`), the settings
  table of `docs/using/dos-settings-file.md` and the switch-to-key columns of
  `docs/using/dos-driver-switches.md`. `scripts/check-ini-template.py` (run
  by the repository's `check-lists`/`check-settings` pass) regenerates all
  four in memory and fails if any file on disk differs, if a switch of
  `parse_cmdline` or `rdcu_switches` has no key and is not in the "no key"
  list, if a name `OsGetConfig` or the class side asks has no row, and if a
  contract identifier of the pinned core has no row.
- **Bounds and defaults.** The generator also emits the bounds (`equ` for
  the assembly, `#define` for C) that `parse_cmdline`, `rdcu_switches` and
  the INIT validator share, and takes the defaults and ranges of contract
  ids from the pinned core's `rdcuhost.h` and the DOS constants of
  `RdcUsbIsoQueueMs` from the lane that owns it. The key table adds no
  `def[]` of its own; `rdcu_svc_settings`'s initializer stays that lane's.
  The check asserts all of this, and that the template is under 32 KB.
- **Test-only keys.** `RdcUsbOhciOutPackets` and the other keys marked test
  in the table are in the template of the test builds only (the generator
  takes a `--test` option), not in the shipped file. A shipped driver reads
  none of them: a file that has one gets a log line, "only read by a test
  build, ignored", and the key is not counted among the accepted settings.

## 12. What Setup writes, and the user document

Decided (maintainers): Setup always writes the file, puts every non-default
setting into it, and keeps the `DEVICE=` line bare of the settings that have
keys. There is no line-length rule.

- **The line.** `DEVICE=<dir>\RDCUDOS.SYS`, with only the switches that have
  no key (`/NOINI` is never written). A switch of the user's `/O` list that
  has a key is written to the file instead, and Setup says so in one line.
  Message (draft): `Setup: N settings were written to RDCUSBD.INI`.
- **Editing in place.** Setup copies the shipped template to `RDCUSBD.INI`
  when no file exists. For each key it sets, it uncomments that key's line
  and changes the value, or, if the line is absent, adds it at the end of
  `[RdcUsb]`. It keeps every comment, every blank line and every line it does
  not own, in their order. A setting at its default is written as a
  commented line, not uncommented.
- **Never replaces a user's file.** Before the first change to an existing
  `RDCUSBD.INI`, Setup saves it once as `RDCUSBD.RDU` (the `.RDU` rule of
  record 0048, section 1.7: never overwritten by a later save). The file is
  never replaced by the template. A file Setup cannot read as text is left
  alone with a message, and the settings go on the `DEVICE=` line as today.
- **Upgrade.** On an upgrade Setup adds the comment blocks (and their
  commented-out lines) of keys the installed file lacks, in the template's
  order, each at its template position (after the preceding key the file
  has), without touching any existing line.
- **Where Setup writes.** An existing line of a key is edited where it
  stands (uncommented if commented). If a key has several active lines, the
  last, which wins, is edited and the others are commented out with a log
  line. Keys with no switch are not set by `/O`; Setup sets them only
  through a new `RDCUINS /SET key=value` option, repeated as needed, and the
  user may edit the file by hand. A key absent from the file is added at its
  template position (after the preceding key of the template), not only at
  the end, so the size of the file never matters. CR LF line ends and a final
  Ctrl+Z are kept as found; a new line takes the file's own line end.
- **Existing switches.** On an upgrade whose `DEVICE=` line carries
  switches that have keys, Setup moves them into the file once, with one
  message, and leaves the line with the switches that have no key.
  `/WINVXD:` is the one exception: each configuration selects its own
  enhanced mode image, so it stays on its own line and is never moved
  (record 0048, section 10.4).
- **A file Setup cannot write** (read-only, a full disk) is left as it was,
  with a message and a nonzero exit, and the settings stay on the line as
  they were.
- **The hash.** Setup records the file's hash after its own write, in the
  install journal beside the other files, for the uninstall test below.
- **Uninstall.** The restore rule of record 0048, section 1.7: the file is
  given back as `RDCUSBD.RDU` only where the live file equals what Setup
  wrote; otherwise the file is left in place with a message, since it holds
  the user's settings.
- `RDCUINS /SHOW` (record 0048, question 1222) prints the file's settings
  beside the line's switches.
- The user document `docs/using/dos-settings-file.md`, as numbered steps
  with a screenshot of the file in an editor: where the file is, how to
  uncomment a line, the rules of precedence and of flags, what an error line
  in the log means, and the table of keys beside their switches. It shares
  the key descriptions with `docs/using/settings.md` of rdc-usb-windows by
  name. `dos-driver-switches.md` gets the key beside each switch and a
  pointer. The `check-settings.py` rule that every switch and key is written
  by Setup and documented applies to the keys too.

## 13. What changes, what stays, how it is tested

Changes: INIT code (the file read, the line parser, the key table include,
the synthetic switch text, the result list); one pointer more in the INIT
parameters; the image's `rdcu_svc_settings` and `OsGetConfig` (merge and
source); Setup; the generator and the check; the user documents. Stays: the
switches and their rules, the resident footprint, the hand-over block layout.

Host tests (the repository's 16-bit CPU model with DOS calls answered by the
test, as for `rdcu_sett_load`, `tests/dos-host/initmodel.py`, and a C test of
`rdcu_svc_settings` and `OsGetConfig`):

0. the default rule: no file, `/NOINI`, the shipped template untouched, a file
   with every key absent, and a file with only commented-out lines each give
   the same settings table and the same per-setting log lines (the source
   `the core's default` or `the driver's default`); the template check
   compares the logs;
1. every line form: sections, case, blanks, comments (both kinds, trailing),
   CR LF, LF, Ctrl+Z, byte order mark, no final newline;
1a. Setup's editor (`src/installer/rdcuedit.c`): a new file from the
    template; a key uncommented in place; a key absent from the file added at
    its template position; duplicate active lines; a key with no switch
    through `/SET`; an upgrade from a line with keyed switches; an upgrade
    adding blocks for new keys without touching a line; CR LF and Ctrl+Z kept;
    a read-only file; the backup made once and never overwritten; the hash
    and the uninstall test;
2. every key kind: flag, decimal, hexadecimal, list, out of range for each
   range, not a number, empty value, duplicate key, key before a section,
   unknown key, a key of another section;
3. size and stream: the template with every line uncommented parses every
   key (the budget check too); a file past the sanity bound; a line split
   across two windows at every offset; a 256-character line; every key of
   the table in one file with none lost;
4. precedence: file only, switch only, both, with a flag and with a number;
5. open, read and close failing each in turn; the path rules of section 3;
6. the merged table: every identifier, and the hand-over snapshot read by
   the VxD model (`tests/win386/vxdmodel.c`) accepted with a file's
   `RdcUsbDebugLevel` 0, 2 and 4, with `/D` and a file level together (3
   wins), and with `RdcUsbHubMultiTt`; `RdcUsbMaxPciBus` and
   `RdcUsbAmdSmbusRev` in the file ignored and logged;
6a. INIT order: `/Q` and `/NOINI` take effect before the file is read; a
    malformed `RdcUsbDosWinVxd`, and `RdcUsbDosWin` while loaded high, still
    load with a log line; the file's values reach the image and
    `OsGetConfig` after the INIT part is gone; the flag 0 and the 33-bit
    number lines;
7. the generator check and its altered copies: a key removed from the
   table, a switch left without a key, a template out of date, a changed
   default.

Guest legs (QEMU, MS-DOS 6.22 and FreeDOS 1.x each; MS-DOS 7.1 once):
no file; the shipped file untouched (its settings log compared with the no-file
log); `/NOINI`; a file only (for example `RdcUsbDosReserveDrives` and the xHCI
timeout, read back by `RDCUTRDO` and the log); switches only; both with one
disagreeing value (the switch wins, logged); a bad file (an unknown key, an
out of range number, a binary file); `DEVICEHIGH` with a file; a USB boot
disk with the driver and the file on it; `DEVICEHIGH` with the template
uncommented (the largest file); and Windows 3.1 in enhanced mode
started with a file's `RdcUsbDebugLevel`, the VxD's log showing the merged
value. Readings only where a host test cannot show the behaviour.

## 14. Decided, and open

Decided by the maintainers (and the design review's fixes, taken in this
record: the streamed read, the debug level's path, the answered-only keys,
the INIT order, the shared bounds, the copy into the image, the INIT-refusing
values dropped, Setup's editing rules): the one file `RDCUSBD.INI` is the shipped
commented sample (no separate sample file); `/NOINI`; Setup always writes the
file and keeps the `DEVICE=` line bare of keyed settings; no boot-root
fallback; this change is built after the lane that makes the hand-over's
count generic, keyed over `RDCU_SET_COUNT`; test-only keys in test builds'
template only.

Open: none for the design. Section 6's final key list is fixed by the
generator at code time from the switch parsers.

## 15. Addendum: the two passes, and the measured sizes

Section 10 estimated 2 to 3 KB of INIT code and data for the reader, the
parser and the key table. That estimate was wrong: it counted the parser and
left out the validator for every key kind, the generated key and recipe
tables, the diagnostics and the result block. Assembled on the layout in
which the sound integration leaves the shell (the mixer settings buffer and
the disk scratch sharing 1,280 bytes), the all-in-the-shell design measured:

| Shell | Base size | Base room | With the settings code | Room |
|---|---|---|---|---|
| default | 62,816 B | 2,720 B | 71,360 B | -5,824 B |
| four ports | 64,624 B | 912 B | 73,168 B | -7,632 B |

(The floors in this section are those of its time: release 1's is 1,024 bytes
at two ports, and the four-port variant is not held; record 0002, section
4.50.)

About 8,544 bytes must therefore not be in the shell. The window and the
line buffer alone, overlaid on the settings or disk buffers, save nothing,
because the cost is the code and tables, not the buffers.

The design is two passes over the file, the file being small and read twice:

1. **Pre-core pass, in the shell.** After the real command line is
   pre-scanned for `/NOINI` and `/Q`, the shell streams the file once and
   handles only the keys whose effect is needed before `load_core`: the pool
   and transfer pool, the drive reservation, the controller lists, the
   Windows selectors (`RdcUsbDosWinVxd`, `RdcUsbDosWin`, `RdcUsbDosNoVxd`),
   the quiet, verbose and log switches, the controller-type exclusions and
   the other keys the shell's own switch parsers read. Its table is
   a minimal generated one (names, kinds, bounds, recipes of those keys
   only). It makes the synthetic switch text of those keys and parses it with
   the existing switch parsers, then the real line over it.
2. **Image pass.** After `setup_pm`, while DOS still owns the boot disk and
   before `RDCUSND.VOL` is read, the shell streams the file a second time,
   complete lines, into a new entry of the 32-bit image. The image owns the
   full generated table (all keys), the validation of every key and every
   diagnostic and the result block (section 8). It ignores the effect of the
   pre-core keys (they have one owner, the shell's pass) but still validates
   them and logs any problem, so the diagnostics are complete and a bad value
   is reported once. The entry runs after pool allocation; it is not moved
   before it.

One generator emits both tables from `rdcusb-keys.txt`; a column marks the
keys of the first pass. The check of section 11 asserts that every key has
exactly one owner of its effect and that the shell's table is the keys so
marked. An assembly-time check, and a test, fail if the four-port room is
below the 912 bytes of the base, and the room numbers before and after are
reported with the change. The synthetic switch text of the image's keys, and
the file-sourced settings with no switch, return to the shell in the result
block as now.

The implementation uses the first 768 bytes of the shared disk scratch for
the read window and line, followed by the terminator, CR lookahead and
the console output buffer. The serial
templates are restored before the second read. The reader and its tables
occupy the mixer buffer until that read, switch replay and console output
return. Temporary switch results occupy the boot summary and are cleared
before the image writes it.

The image's stream entry uses the existing INIT entry selector with a
distinct parameter mark. A packed request in `rdcuini2.h` and
`rdcuini2.inc` carries cleaned lines and the final file status, and
returns pass-2 switch text, the version 2 result address and size, and
formatted console messages for each request. The result layout and regular INIT parameters
are unchanged. The log keeps the diagnostic counts, including omitted
rows. Both passes apply their own synthetic switches and then their own
command-line switches. The numeric debug level is merged by the image
with the late `/D` switch.

| Shell | Base size | Base room | Two-pass size | Two-pass room |
|---|---:|---:|---:|---:|
| default | 62,816 B | 2,720 B | 62,720 B | 2,816 B |
| four ports | 64,624 B | 912 B | 64,528 B | 1,008 B |

The shell assembly and the host room checks enforce both base floors.

The reader closes the file between passes. It compares the first and second
DOS statuses, byte counts, rolling checksums and truncation flags before
replaying late switches. The first status and the rows committed by the shell
supply the pre-core part of the result, including the line and offered value.
If the file changes or only one read succeeds, INIT reports the change and
keeps the pre-core effects. The real command line still applies.

A failed image request clears the pending text and result size and reports
that the settings file diagnostics are unavailable. A failure at END also
restores the shell's state from before replay. The shell then applies the
late real switches and continues INIT.

When this second read was added (commit 8f77f3f3, core pin 0b0a0fef,
contract 0.43) the default shell had 2,800 B of room and the four-port shell
992 B. The current figures are in "xHCI packet alignment and doorbell
read-back" below.

## Isochronous queue duration

`RdcUsbIsoQueueMs` is read in pass 2 and passed to the core as setting 9.
The DOS default is 320 ms, including with no file or no valid assignment.
The row accepts the core table's unsigned 32-bit range. Zero requests the
core's usual queue. The setting has no DOS switch.
The hand-over carries the effective value to the enhanced-mode VxD.
The INIT and contract models check the default and an explicit zero.

## xHCI packet alignment and doorbell read-back

At contract 0.47 (settings table version 6, twelve entries; rdc-usb-core
record 0121, sections 8 and 9) the core adds two xHCI settings, and this host
reads each as a key in `[RdcUsb]` with a switch that overrides the file:

| Key | Contract entry | Switch |
|---|---|---|
| `RdcUsbXhciPacketAlign` | 10, `RDCU_SET_XHCI_PACKET_ALIGN` | `/XPALIGN:n` |
| `RdcUsbXhciDoorbellReadback` | 11, `RDCU_SET_XHCI_DOORBELL_READBACK` | `/XDBREAD:n` |

The core gives each value its meaning: 0 off, 1 on for the Renesas uPD720201
and uPD720202 only, 2 on every xHCI controller at the user's own risk, and a
value above 2 read as 1 and logged by the core. The default, 1, comes from the
core's header like the other contract rows. The host passes any value it
finds, as the usb-windows fill passes any DWORD: each row accepts the table's
unsigned 32-bit range, with no clamp and no other bound, so that the core
judges the same value on both hosts. With neither key nor switch the entry is
absent and the core takes its default; `/NOINI` leaves the keys unread and the
switches still apply.

Both are pass-2 rows with no switch text: the file's value reaches the image
alone, through its parser, as `RdcUsbIsoQueueMs` does, and no INIT effect of
the shell reads it. Each switch is read by `parse_cmdline`
(`src/dos/rdcudos.asm`), in this repository's new assembly there (D43): the
token, compared after the shell's upper-casing, is the name and a colon; the
digits are read from the untruncated option up to the token's end. A value of
up to 32 bits is written into the key's row with the switch as its source, as
`ini_mark` writes the real line's other switches; no digit, another character
in the option, or a value past 32 bits passes the switch over, and the last
one given wins. Pass 1's mark is replaced by the image's rows at pass 2's emit
(`rdcuini3.c`), and pass 2's real line marks the row again, so the image's END
takes the switch over the file. The parser also writes the value, with a
given byte, into the shell's switch block (`hcsw`, its reserved bytes at +8
and +20, twelve apart as the two keys' rows), which the image reads after
its settings results (`rdcu_ini_xhci_rules`, `src/dos/rdcuos.c`): when the
late stream fails and INIT falls back, no row is handed over, and the
switches still reach the core, `/NOINI` included. The code sits in the INI
workspace, which is
dead after INIT; to fit it there, the shell's pass-1 key table leaves out
the `RdcUsb` prefix its names share, and `ini_parse_line` matches that prefix
once against the section's name (`gen-ini-template.py`); the workspace then
leaves 8 bytes beyond the serial code's backup, with the settings file's
name moved out of it into the INIT part. The larger offer moves the
INIT part 24 bytes on, and the loader's messages share the driver's name in
every image, printed by `ldr_print` before each line, the text unchanged.
With the proof lines worded by the image and the boot summary's buffer in
the settings buffer (record 0002, section 4.50) the INIT part has room again:
measured at this change, 5,488 bytes at two ports in `RDCUDOS.SYS` (3,680 at
four) and 5,424 in `RDCUDOSF.SYS` (3,616 at four), each well above the
2,720 and 912 floors. The INI workspace is the tight part, 8 bytes beyond the
serial code's backup, so a further switch parsed in the workspace needs a
room plan before its code is written. Both entries are xHCI-only in the hand-over (`rdho_setting_state`, excluded by `/NOXHCI`), and
the twelve rows are in the hand-over's tables (record 0010, section 19.8), whose size tells them apart
from those of another number of rows. Setup's own writes
leave both keys commented, as the shipped sample has them, so the core takes
its default, 1. A switch the user gives after Setup's `/O`, or has on the
driver's `DEVICE=` line, is carried into the file as the key with its value
unchanged, a value above 2 included, as every other switch is moved
(`dos_switches`, `src/installer/rdcusetu.c`); dropping it would change what
the driver does. No earlier release had these switches, so an upgrade carries
one only where the user wrote it on the line by hand. The Setup host test
(`tests/installer/insttest.c`) holds both: the two switches moved unchanged,
and neither key written without them.

The INIT model (`tests/dos-host/initmodel.py`) runs the shell's parse and the
image's parser for an absent key, the values 0, 1, 2, 7 and 4294967295 from
the file, a value past 32 bits, each switch over the file, `/NOINI` with a
switch, and malformed switches, and holds the settings snapshot's rows 10 and
11 and the log's sources to them. The contract model (`ctmodel.c`) and its
altered copies (`ctalter.py`) check the values reach the table unchanged and
apart, absent without a key, and the hand-over's exclusion; the VxD model
accepts the twelve-row offer and refuses the ten- and eleven-row sizes and an
eleven-row or version 5 table.

## Recording beside keyboards behind a hub

At contract 0.51 (settings table version 7, thirteen entries; rdc-usb-core
record 0129) the core adds `RdcUsbIsoBeforeInterrupt`, entry 12, for EHCI. It is
a key with no switch, like `RdcUsbUsb3Hubs`: the core's log names it when it
places a recording so, and a user whose keyboard misses keys then needs a way to
turn it off. The default, 1, is the core's. Without the key the entry is absent.
In the hand-over it is an EHCI-only row, excluded by `/NOEHCI`; the thirteen-row
offer is layout 21 (record 0010, section 19.8).
