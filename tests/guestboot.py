"""Optional 5.30 Risc PC boot comparison. Supply a legally obtained ROM.
Run from the source directory after make all build/podcheck.ffa.
"""
from pathlib import Path
import subprocess
import sys
import tempfile
import re
import zipfile

rom=Path(sys.argv[1]).resolve(strict=True)
exe=Path("build/probe").resolve(strict=True)
pod=Path("build/podcheck.ffa").read_bytes()
with zipfile.ZipFile("build/NativeRPC.zip") as archive:
    welcome=archive.read("!RPCEmu/HostFS/Welcome")
with tempfile.TemporaryDirectory() as cwd:
    root=Path(cwd)
    (root/"HostFS").mkdir()
    (root/"HostFS/Welcome").write_bytes(welcome)
    (root/"Modules").mkdir()
    (root/"Modules/PodCheck").write_bytes(pod)
    def boot(slots,extra):
        (root/"Modules/Order").write_text("PodCheck\n" if extra else "")
        run=subprocess.run([exe,rom,str(slots),"-","2","32","host"],cwd=root,
                           timeout=600,capture_output=True,text=True,check=True)
        log=run.stdout
        assert log.index("Podule module 2")<log.index("Raw ROM")<log.index("HostFS protocol 3")
        if extra:assert log.index("Podule module 3 PodCheck")<log.index("Raw ROM")
        summary=re.search(r"HostFS registered=1 calls=(\d+) bytes=(\d+) written=0 errors=0",log)
        assert summary,log[-650:]
        print(slots,extra,summary.group())
        return tuple(map(int,summary.groups()))
    assert boot(920,False)==(12,len(welcome))
    calls,n=boot(500,True)
    assert calls>0 and n==0
    print("PASS 5.30 guest read and early third module")
