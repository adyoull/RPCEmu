"""Optional 5.30 guest check. Supply your own raw ROM. Inspect build/dhcp.ppm."""
from pathlib import Path
import os, subprocess, sys, tempfile, shutil, re

root=Path(__file__).resolve().parents[1]
cross=os.environ.get('CROSS',str(Path.home()/'gccsdk/cross/bin/arm-unknown-riscos-'))
rom=Path(sys.argv[1]).resolve(strict=True)
ram=sys.argv[2] if len(sys.argv)>2 else '32'
video=sys.argv[3] if len(sys.argv)>3 else '2'
target=root/'build'/'dhcp.ppm'
with tempfile.TemporaryDirectory() as name:
    d=Path(name)
    for child in ['Modules','HostFS','build']:
        (d/child).mkdir()
    def run(*args):
        subprocess.run(args,cwd=d,check=True)
    run(cross+'as','-o','test.o',root/'tests/netguest.s')
    run(cross+'ld','-e','0','--section-start','.text=0','-o','test.elf','test.o')
    run(cross+'objcopy','-O','binary','-j','.text','test.elf','Modules/DHCPCheck')
    (d/'Modules/Order').write_text('DHCPCheck\n')
    result=subprocess.run([root/'build/probe',rom,'800','-','2',ram,'netcli',video],
                          env=dict(os.environ,DUMP_FRAME='1'),cwd=d,check=True,
                          capture_output=True,timeout=150,text=True)
    print(result.stdout[-480:])
    shutil.copyfile(d/'build/last.ppm',target)
    assert re.search(r'NAT driver=1 tx=[1-9]\d* rx=[1-9]\d* drops=\d+ errors=0',result.stdout)
    print('Inspect',target,'for',ram,'MB RAM,',video,'MB VRAM, rpcem0, lease, gateway and resolver')
