#!/usr/bin/env python3
"""Check the controller frame route and its altered copies."""
import re
from pathlib import Path


def lifecycle(source):
    registration = "rdcu_cls_ctl(h, h->ctl)"
    withdrawal = "rdcu_cls_ctl(h, RDCU_NULL)"
    create = source.index("RdcuCtlCreate(h, &h->id, &h->ctl);")
    created = source.index("h->state = HCC_CREATED;", create)
    return (
        source.count(registration) == 1
        and registration in source[create:created]
        and len(re.findall(r"RdcuCtlDestroy\(h->ctl\);", source)) == 2
        and len(re.findall(re.escape(withdrawal) + r";\s*RdcuCtlDestroy\(h->ctl\);", source)) == 2
    )


def main():
    dos = Path(__file__).resolve().parents[2] / "src/dos"
    source = (dos / "rdcuhcc.c").read_text(encoding="ascii")
    binding = (dos / "rdcuclb.c").read_text(encoding="ascii")
    if "RdcuClAcSetCtl(host, ctl);" not in binding:
        print("FAIL controller frame route through class binding")
        return 1
    for label, text, expected in (
        ("controller frame route", source, True),
        ("missing registration", source.replace("rdcu_cls_ctl(h, h->ctl)", "(void)h"), False),
        ("missing withdrawal", source.replace("rdcu_cls_ctl(h, RDCU_NULL)", "(void)h", 1), False),
    ):
        if lifecycle(text) != expected:
            print("FAIL " + label)
            return 1
        print("OK " + label)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
