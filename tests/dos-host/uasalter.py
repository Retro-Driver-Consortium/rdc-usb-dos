"""Relink ctlink with one altered class or xHCI unit at a time."""

import argparse
import os
from pathlib import Path
import subprocess
import sys


MUTANTS = (
    ("given-up-taken-for-gone", "rdcumssg", "    transport.GivenUp = MscUasGivenUp;\n", "    transport.GivenUp = NULL;\n",
     "a drive given up fails the flush of its writes, as one that is there"),
    ("transient-command-buffer", "rdcumssg", "        bounce = b->CommandData;",
     "        bounce = RdcuClMemAlloc(cmd->DataLength);",
     "full UAS command reuses its resident buffer"),
    ("uncertain-data-protect", "ctlink",
     "        if (sense.Key == 7 && sense.Asc == 0x27) return -3;", "",
     "admitted DATA PROTECT reports write protection without retry"),
    ("retry-data-protect", "ctlink", "if (r == -2 || r == -3 || r == BLK_WRITE_UNCERTAIN) break;",
     "if (r == -2 || r == BLK_WRITE_UNCERTAIN) break;",
     "admitted DATA PROTECT reports write protection without retry"),
    ("fold-data-protect", "ctlink",
     "            r = dev_rw(d, lba512, n, bounce, 1);\n            if (r) return r == -3 ? -3 : -1;",
     "            r = dev_rw(d, lba512, n, bounce, 1);\n            if (r) return -1;",
     "admitted DATA PROTECT reports write protection without retry"),
    ("no-gone-ticket-poll", "xhci_adapt_off", "obj->RemovalNotSignalled = 1;",
     "obj->RemovalNotSignalled = 0;", "DOS xHCI start enables Gone-port ticket polling"),
    ("no-usb-identity", "rdcumsux", "m->Identity = ReadIdentity(m, descriptor);",
     "m->Identity = 0;", "different UAS disk cannot reclaim drive 80h"),
    ("dense-uas-key", "rdcumsux",
     "        unit->Identity = m->Identity ^ ((lun << 28) | (lun >> 4));",
     "        unit->Identity = m->Identity ^ ((ULONG)unit->Lun << 28);",
     "surviving UAS LUN cannot reclaim LUN 0's drive 80h"),
    ("dense-uas-letter", "rdcumsux", "    info->Number = (UCHAR)MscUnitLun(unit);", "",
     "surviving UAS LUN keeps its reserved letter"),
    ("truncate-uas-lun", "rdcumsux", "((lun << 28) | (lun >> 4))", "(lun << 28)",
     "upper UAS LUN bits distinguish it from LUN 5"),
    ("accept-empty-uas", "rdcumsux",
     "    MscFree(m);\n    return RDCUCL_E_NOT_SUPPLIED;",
     "    *inst = m;\n    return RDCUCL_OK;",
     "short bridged INQUIRY falls back to BOT"),
    ("require-uas-medium", "rdcumsux", "if (inst->Units[lun].Standing) {",
     "if (inst->Units[lun].Standing && inst->Units[lun].MediaReady) {",
     "empty removable unit still binds UAS"),
    ("no-unit-probe-gate", "rdcuuasx", "inst->Attaching = TRUE;", "",
     "unit discovery stops before an unpublished port reset"),
    ("no-uas-preference", "rdcumssg", "candidate->HighBulk = high && candidate->HighBulk;",
     "candidate->HighBulk = FALSE;", "UAS/BOT choice reaches the DOS slot"),
    ("require-valid-alternates", "rdcumssg",
     "if (!MscCollect(&probe, list, index, order, &count, &valid)) {",
     "if (!MscCollect(&probe, list, index, order, &count, &valid) || !valid) {",
     "native BOT config binds at alternate zero"),
    ("no-native-protocol-on-length-mismatch", "rdcumssg",
     "alts->NativeProtocol = d[7];",
     "alts->NativeProtocol = lengthMatches ? d[7] : 0;", "native BOT config logs protocol 50h"),
    ("ignore-pipe-usage", "rdcumssg",
     "alts->HighBulk = UasParseConfig(pipes->Config.Bytes, pipes->Config.Length, &parsed) == UAS_CFG_OK;",
     "alts->HighBulk = TRUE;", "invalid pipe usage cannot rank BOT ahead of a later UAS interface"),
    ("no-probe-budget", "rdcumssg", "rdcu_lock_depth == 0 && rdcu_on_work_stack() && rdcu_budget_spent()",
     "FALSE", "large configuration checks the worker allowance in batches"),
    ("scan-membership-again", "rdcuclad",
     "    if (snapshot != NULL) {", "    if (FALSE) {",
     "large configuration bounds the longest modeled turn"),
    ("full-config-engine-parse", "rdcumssg",
     "            RdcuClAcUasView(dev, &b->UasConfig);",
     "", "UAS engine parses only the compact alternate"),
    ("skip-default-cbi", "rdcumssg", "    } else if (alts.NativeProtocol == MSC_PROTO_CBI || alts.NativeProtocol == MSC_PROTO_CBI_INT) {",
     "    } else if (FALSE) {", "default CBI reads with an extra UAS alternate"),
    ("ignore-data-out-admission", "rdcumssg",
     "    if (admitted || cmd->Transferred != 0) {", "    if (cmd->Transferred != 0) {",
     "CHECK CONDITION during data-out issues exactly one WRITE IU"),
    ("full-candidate-table", "rdcumssg", "RdcuClMemAlloc(slots * sizeof(*list))",
     "RdcuClMemAlloc(256 * sizeof(*list))", "native BOT attaches with a 20 KiB heap run"),
    ("full-bot-shadow-allocation", "rdcuclad", "RdcuSvcMemAlloc(AD_BOT_VIEW_SIZE)",
     "RdcuSvcMemAlloc(dev->U->ConfigLength)", "nonzero BOT fallback uses a compact shadow"),
    ("retry-short-write", "rdcumssg", "    if (admitted || cmd->Transferred != 0) {",
     "    if (cmd->Status == RDCUUAS_SRB_DATA_OVERRUN) return FALSE;\n"
     "    if (cmd->Transferred != 0) {", "short data-out issues exactly one WRITE IU"),
    ("retry-deferred-check", "rdcumssg", "    if (admitted || cmd->Transferred != 0) {",
     "    if (response == 0x73) return FALSE;\n"
     "    if (cmd->Transferred != 0) {", "deferred CHECK CONDITION issues exactly one WRITE IU"),
    ("block-busy-retry", "rdcumssg", "    if (cmd->Status == RDCUUAS_SRB_BUSY) {",
     "    if (FALSE) {", "a pre-execution BUSY permits a fresh WRITE IU"),
    ("write16-not-watched", "rdcumssg", "(cmd->Cdb[0] == 0x2A || cmd->Cdb[0] == 0x8A)", "cmd->Cdb[0] == 0x2A",
     "ambiguous UAS write fails once after accepting data"),
    ("lose-uncertain-write", "rdcumssg", "        MscWriteUncertain = TRUE;", "",
     "ambiguous UAS write fails once after accepting data"),
    ("replay-uncertain-write", "ctlink", "if (r == -2 || r == -3 || r == BLK_WRITE_UNCERTAIN) break;",
     "if (r == -2 || r == -3) break;", "ambiguous UAS write fails once after accepting data"),
    ("failed-drive-numbers-swapped", "rdcumssg", "b->Id >> 16, b->Id & 0xFFFFUL);",
     "b->Id & 0xFFFFUL, b->Id >> 16);",
     "a drive that fails as UAS is named in the log by its vendor and product"),
    ("lost-stream-handles-called", "rdcuclad", "for (i = p->StreamsLost ? p->Streams : 0; i <= p->Streams; i++) {",
     "for (i = 0; i <= p->Streams; i++) {",
     "no stream handle is used after a failed close of the streams"),
    ("probe-stall-not-reread", "rdcumssg", "if (s == RDCUCL_E_STALL && RdcuClPipeReset(in) == RDCUCL_OK) {",
     "if (0) {", "a probe's stalled status is read once more"),
    ("uas-alone-before-bulk-only", "rdcumssg", "if (list[index[order[i]] - 1].Bot != NULL) botFirst = TRUE;",
     "", "a Bulk-Only interface goes before one of UAS alone at SuperSpeed"),
    ("corrupt-write-sector", "ctlink", "memcpy(model_high_sector, b, n);",
     "memcpy(model_high_sector, b, n);\n                    model_high_sector[127] ^= 1;",
     "DOS storage slot writes and reads a sector through UAS"),
    ("truncate-uas-lba", "ctlink",
     "((unsigned)b[18] << 24) | ((unsigned)b[19] << 16) |",
     "", "UAS reads the separately seeded high LBA"),
    ("omit-super-companion", "ctlink", "memcpy(model_config + next, companion, sizeof(companion));",
     "memset(model_config + next, 0, sizeof(companion));\n"
     "            model_config[next] = sizeof(companion);",
     "SuperSpeed descriptor carries a 1024-byte bulk packet and companion"),
    ("accept-invalid-super-endpoint", "ctlink",
     "if (model_speed == RDCU_SPEED_SUPER && !ModelSuperEndpoint(ep, model_config + model_length))",
     "if (FALSE)", "SuperSpeed fixture rejects a missing companion"),
    ("stale-descriptor-sense-log", "ctlink", "        snprintf(model_rw_log, sizeof(model_rw_log), \"%s\", s);",
     "        if (strstr(s, \"sense 7/27/01\") == NULL || ++model_protect_logs % 2 != 0)\n"
     "            snprintf(model_rw_log, sizeof(model_rw_log), \"%s\", s);",
     "DATA PROTECT Status IU gives DOS write protection and decoded sense"),
    ("no-bot-select", "rdcumssg", "s = RdcuClIfSelect(dev, ifn, b->BotAlt);", "s = RDCUCL_OK;",
     "BOT alternate explicitly selected"),
    ("reselect-default-bot", "rdcumssg", "b->BotAlt != 0 || !RdcuClAcKnownDefault(dev)",
     "b->BotAlt != 0 || triedUas", "known default BOT needs no second select"),
    ("accept-empty-native", "rdcumssg", "s == RDCUCL_OK && !RdcuMsHasStandingUnit(b->Units)",
     "FALSE", "empty BOT probe advances to the working interface"),
    ("ignore-native-selection", "rdcumssg",
     "(RdcuClAcSelectOwed(dev) && !cleanNativeRefusal)",
     "(triedUas && RdcuClAcSelectOwed(dev) && !cleanNativeRefusal)",
     "unsettled native select stops the interface walk"),
    ("block-clean-native-refusal", "rdcumssg",
     "(RdcuClAcSelectOwed(dev) && !cleanNativeRefusal)",
     "RdcuClAcSelectOwed(dev)", "clean native select refusal permits another interface"),
    ("ignore-native-kept", "rdcumssg",
     "s = RdcuMsClass.Attach(host, dev, ifn, &b->Units);\n"
     "        /* The native core can report a retained probe as a generic failure. */\n"
     "        if (RdcuClAcKept(dev)) {",
     "s = RdcuMsClass.Attach(host, dev, ifn, &b->Units);\n        if (FALSE) {",
     "kept native INQUIRY stops the interface walk"),
    ("no-wait-work", "rdcuclch", "            RdcuClChPeerTurn(host);", "",
     "a timed-out command runs engine Work"),
    ("stall-blocks", "rdcuclad",
     "dev->SelState == AD_SEL_FRESH ? AD_SEL_OWED : AD_SEL_STOPPED;",
     "AD_SEL_STOPPED;", "UAS selection follows the settling limit"),
    ("retry-after-rollback", "rdcuclad",
     "dev->SelState == AD_SEL_FRESH ? AD_SEL_OWED : AD_SEL_STOPPED;",
     "dev->SelState != AD_SEL_OWED ? AD_SEL_OWED : AD_SEL_STOPPED;",
     "UAS selection follows the settling limit"),
    ("no-device-rank", "rdcumssg",
     "candidate->HighBulk ? 0U : 1U))",
     "1U))",
     "device-wide UAS rank selects only the storage candidate"),
    ("no-reset-generation", "rdcumssg",
     "        RdcuMsClass.ResetEnd(b->Units, s);\n        if (s == RDCUCL_E_GONE",
     "        if (s == RDCUCL_E_GONE", "reset rejects the old medium generation"),
    ("no-lun-generation", "rdcumssg", "                MscLunChanged(b, cmd->Unit);", "",
     "LUN reset rejects the old medium generation"),
    ("no-kept-status-latch", "rdcuclad",
     "    p->Held = 1;\n    p->Dev->Kept = TRUE;\n    x = s->Xfer;",
     "    p->Held = 1;\n    x = s->Xfer;", "kept shared status retires the binding before unplug"),
    ("no-kept-control-latch", "rdcuclad",
     "        RDCU_TOKEN t = AdLock(u->Host);\n        dev->Kept = TRUE;\n        AdUnlock(u->Host, t);\n"
     "        lost = TRUE;",
     "        lost = TRUE;", "kept GET MAX LUN stops the interface walk"),
    ("trust-failed-max-lun", "rdcumssg", "    } else if (s != RDCUCL_E_STALL) {",
     "    } else if (FALSE) {", "a failed GET MAX LUN keeps the drive on Bulk-Only"),
    ("bind-stuck-probe", "rdcumssg", "        if (r < 0 && !MscPeekRecover(b, in, out, ifn)) {",
     "        if (FALSE) {", "a probe that does not recover leaves the drive unbound"),
    ("no-pool-recheck", "rdcumssg", "if (s == RDCUCL_OK && super && !rdcu_uas_pool_room(2)) {",
     "if (FALSE) {", "a bind that leaves no room for a further drive is undone"),
    ("remember-pool-shortage", "rdcumssg", " && s != RDCUCL_E_NOMEM &&", " &&",
     "a drive refused for pool room is offered UAS again"),
    ("remember-refused-streams", "rdcumssg", "!noStreams && ", "", "a refusal of streams leaves the drive offered UAS"),
    ("excuse-failed-rollback", "rdcuclad", "                clean = FALSE;\n", "",
     "a failed rollback keeps the drive on Bulk-Only afterwards"),
    ("remember-refused-open", "rdcuclad", "        if (clean) {\n", "        if (FALSE) {\n",
     "a later open refused leaves the drive offered UAS"),
    ("list-departed-rollback", "rdcuclad", "if (closed != RDCU_E_GONE) {", "if (TRUE) {",
     "a drive that left between two opens is offered UAS again"),
    ("excuse-failed-select", "rdcuclad", "        dev->StreamsRefused = FALSE;\n    }\n    if", "    }\n    if",
     "no streams and a failed restore keeps the drive on Bulk-Only"),
    ("unplug-lists-drive", "rdcumssg", "        RdcuUasClass.ResetBegin(b->Engine);",
     "        if (MscEngineReset(b)) MscRemember(b);\n        RdcuUasClass.ResetBegin(b->Engine);",
     "a drive pulled during a read is offered UAS again"),
    ("forget-reset-drive", "rdcumssg", "(s != RDCUCL_OK || MscEngineReset(b))", "s != RDCUCL_OK",
     "a port reset that finds the drive again lists it"),
    ("forget-second-reset", "rdcumssg", "            MscStrike(b);\n", "",
     "a second reset that finds nothing keeps a drive with Bulk-Only on it"),
    ("probe-goes-on-kept", "rdcumssg", "    if (RdcuClAcKept(b->Dev)) {\n        *stuck = TRUE;\n    }\n", "",
     "a kept GET MAX LUN ends the drive's binding with no command sent"),
    ("probe-takes-any-tag", "rdcumssg", "RdcuClUtGet32(buf + 4) != tag", "buf[4] != (UCHAR)tag",
     "a probe status with a wrong tag keeps the drive off UAS"),
    ("probe-ignores-residue", "rdcumssg", " || RdcuClUtGet32(buf + 8) != 0", "",
     "a probe status with a residue keeps the drive off UAS"),
    ("forget-failed-restore", "rdcumssg",
     "            MscRemember(b);\n        }\n        return s;",
     "        }\n        return s;", "a failed restore keeps the drive on Bulk-Only afterwards"),
    ("loader-takes-uas", "ctlink", "    if (rdcu_mode != RDCU_MODE_BOOT) return 0;",
     "    return 0;", "the loader binds no UAS-only drive"),
    ("no-own-sweep", "rdcumssg", "    MscOwnSweep(b);", "",
     "kept transfer retires engine heap but keeps its DMA"),
)


def run(args, cwd):
    return subprocess.run(args, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, encoding="ascii", errors="replace", timeout=60)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--core", required=True, type=Path)
    ap.add_argument("--adapt", required=True, type=Path)
    ap.add_argument("--objects", required=True, type=Path)
    ap.add_argument("--work", required=True, type=Path)
    ap.add_argument("compiler", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    objects = sorted(p.resolve() for p in a.objects.iterdir() if p.suffix in (".obj", ".o"))
    cc = a.compiler[1:] if a.compiler and a.compiler[0] == "--" else a.compiler
    if not cc or not any(p.stem == "ctlink" for p in objects):
        ap.error("pass the ctlink objects and the host compiler after --")
    for name, stem, old, new, failure in MUTANTS:
        folder = (a.work / name).resolve()
        folder.mkdir(parents=True, exist_ok=True)
        test = a.adapt.parents[1] / "tests" / "dos-host"
        source_dir = {"ctlink": test, "xhci_adapt_off": a.core / "src" / "xhci"}.get(stem, a.adapt)
        source = (source_dir / (stem + ".c")).read_text(encoding="ascii")
        if name in ("replay-uncertain-write", "retry-data-protect", "fold-data-protect"):
            source = source.replace('#include "rdcublk.c"',
                                    (a.adapt.parent / "common" / "rdcublk.c").read_text(encoding="ascii"))
        elif name in ("uncertain-data-protect", "loader-takes-uas"):
            dos = a.adapt.parent / "dos"
            stor = (dos / "rdcustor.c").read_text(encoding="ascii")
            stor = stor.replace('#include "rdcurw.c"', (dos / "rdcurw.c").read_text(encoding="ascii"))
            source = source.replace('#include "rdcustor.c"', stor)
        elif stem == "ctlink" and name != "stale-descriptor-sense-log":
            source = source.replace('#include "uasmodel.h"', (test / "uasmodel.h").read_text(encoding="ascii"))
        if name == "scan-membership-again":
            loop = "for (d = cfg; d != NULL; d = AdNextDesc(d, cend)) {"
            assert source.count(loop) == 1
            source = "extern void ModelProbeVisits(unsigned);\n" + source.replace(
                loop, loop + "\n            ModelProbeVisits(1);")
        if name == "stale-descriptor-sense-log":
            source = "static unsigned model_protect_logs;\n" + source
        if source.count(old) != 1 or sum(p.stem == stem for p in objects) != 1:
            raise SystemExit(name + ": source or object not found exactly once")
        mutated = folder / (stem + ".c")
        source = source.replace(old, new)
        if name == "transient-command-buffer":
            tail = "    RdcuClChRelease(b->Host);\n}\n\nULONG RdcuMsXportLun"
            assert source.count(tail) == 1
            source = source.replace(tail, "    if (!b->Stopping) RdcuClMemFree(bounce);\n" + tail)
        if name == "no-wait-work":
            source = ("#if !defined(RDCU_CL_BIGMEM) || !defined(RDCU_API_V09) || RDCU_API_V09 != 0\n"
                      "#error no-wait-work must use the API 0 class memory configuration\n"
                      "#endif\n" + source)
        mutated.write_bytes(source.replace("\n", "\r\n").encode("ascii"))
        exe = folder / "ctlink.exe"
        result = run([*cc, "-fe=" + str(exe), "-fo=" + str(folder) + os.sep, str(mutated),
                      *(str(p) for p in objects if p.stem != stem)], folder)
        if result.returncode:
            sys.exit(name + ": compiler or linker failed\n" + result.stdout)
        result = run([str(exe)], folder)
        if result.returncode != 1 or "FAIL " + failure not in result.stdout:
            sys.exit(name + ": intended check did not reject the altered copy\n" + result.stdout)
        print(name + ": caught by " + failure)
    print("uasalter: %d altered copies caught" % len(MUTANTS))


if __name__ == "__main__":
    main()
