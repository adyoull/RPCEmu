# SPDX-License-Identifier: GPL-2.0-or-later
"""Optional integration test. Run after make host with a local 4.02 ROM.
python3 tests/shutdown402.py /path/to/ROM402
"""
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
rom = Path(sys.argv[1]).resolve(strict=True)
cross = os.environ.get("CROSS", str(Path.home() / "gccsdk/cross/bin/arm-unknown-riscos-"))
with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    def run(*args):
        return subprocess.run(args, cwd=work, check=True, text=True,
                              stdout=subprocess.PIPE, timeout=600).stdout

    (work / "Modules").mkdir()
    run(cross+"as", "-o", "diag.o", root/"tests/shutdown402.s")
    run(cross+"ld", "-e", "0", "--section-start", ".text=0", "-o", "diag.elf", "diag.o")
    run(cross+"objcopy", "-O", "binary", "-j", ".text", "diag.elf", "Modules/Diag")
    (work / "Modules/Order").write_bytes(b"Diag\n")
    (work / "HostFS").mkdir()
    (work / "HostFS/Welcome").write_bytes(b"hello")
    # Stock CMOS expects IDE :4. Without it a separate ADFS error can
    # mask the HostFS result from OS_FSControl 23.
    with (work / "Blank").open("wb") as image:
        image.truncate(16 << 20)
    log = run(root/"build/probe", rom, "625", "Blank", "2", "256", "shutdown402", "8")
    # The module only reads the file if shutdown and reopen both succeeded.
    assert re.search(r"HostFS registered=1 calls=\d+ bytes=5 written=0 errors=0\b", log), log[-1000:]
    print("PASS FileSwitch shutdown and HostFS reopen in RISC OS 4.02")
