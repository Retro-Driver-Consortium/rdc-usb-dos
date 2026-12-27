"""Run the part 5 two-LUN fixture with the target present before DOS starts."""

import re
import sys

import hostrun


class AtStart(hostrun.Run):
    def __init__(self, args):
        super().__init__(args)
        # Isolate the two initial UAS volumes from the main scenario's BOT disk.
        bios = self.topo["by_role"].pop("bios")
        self.topo["sticks"].remove(bios)
        self.topo["at_boot"].remove(bios["qdev"])

    def uas_lun_volumes(self, before):
        log = self.initial_log[before:]
        slots = re.findall(r"^dos: blk: slot (\d+): a disk,", log, re.M)
        parts = re.findall(r"^dos: blk: disk(\d+) part 0 -> ([A-Z]):", log, re.M)
        self.result["initial_lun_publication"] = {"slots": slots, "partitions": parts}
        if len(slots) != 2 or len(parts) != 2:
            return []
        # blk_register inserts new disks in registration order. blk_scan_fixed
        # later publishes the removable disks in ascending disk-index order.
        return [(int(slot), disk, letter) for slot, (disk, letter) in
                zip(slots, sorted((int(disk), letter) for disk, letter in parts))]

    def uas_main(self):
        # This leg checks initial enumeration and independent LUN I/O.
        return False

    def start(self):
        smm_rule = hostrun.smm_rule

        def start_paused(cmd, smm):
            smm_rule(cmd, smm)
            cmd.append("-S")

        hostrun.smm_rule = start_paused
        try:
            super().start()
            self.add_scsi_stick(self.topo["by_role"]["plug"])
            self.result["target_attached_before_cpu_start"] = True
            self.q.cmd("cont")
        except BaseException:
            self.stop()
            raise
        finally:
            hostrun.smm_rule = smm_rule

    def sc_main(self):
        self.initial_log = self.log_e9()
        self.uas_probe(0, "initial boot")
        self.result["checks"]["both LUNs published at initial boot"] = (
            self.uas_lun_io(0) is not None
        )


if __name__ == "__main__":
    hostrun.Run = AtStart
    sys.exit(hostrun.main())
