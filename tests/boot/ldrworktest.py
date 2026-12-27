"""Check that overlapping loader suites can run the same copy in one work root."""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import sys
import tempfile
import threading
from unittest.mock import patch

import ldrtest


def main(boot_obj, work_root):
    boot_obj = Path(boot_obj).resolve()
    work_root = Path(work_root).resolve()
    if boot_obj in (work_root, *work_root.parents):
        raise RuntimeError("boot object cleanup would remove live loader copies")
    work_root.mkdir(parents=True, exist_ok=True)
    first_ready = threading.Event()
    second_done = threading.Event()

    def check_copy(index, alt, nasm, repo, work, sector):
        output = Path(work) / "RDCUBOOT.BIN"
        output.write_bytes(sector)
        if sector == b"first":
            first_ready.set()
            if not second_done.wait(30):
                raise RuntimeError("second loader copy did not finish")
        if output.read_bytes() != sector:
            raise RuntimeError("loader copy output was overwritten")
        return 0

    with tempfile.TemporaryDirectory(prefix="ldrwork-", dir=work_root) as root:
        with patch.object(ldrtest, "check_copy", check_copy), ThreadPoolExecutor(1) as pool:
            # Separate invocations can submit the same copy number at the same time.
            item = (40, None, None, None, root, 0)
            first = pool.submit(ldrtest.alter_one, item + (b"first",))
            try:
                if not first_ready.wait(30):
                    raise RuntimeError("first loader copy did not reach its work directory")
                ldrtest.alter_one(item + (b"second",))
            finally:
                second_done.set()
            first.result()
        if any(Path(root).iterdir()):
            raise RuntimeError("loader copy left its work directory behind")
    print("ldrworktest: overlapping loader copies keep and clean their own files")


if __name__ == "__main__":
    main(*sys.argv[1:])
