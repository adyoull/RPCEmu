"""Use a private ROM and disposable guest directory. Loopback only."""
import os, socket, subprocess, sys, tempfile, shutil, time
from pathlib import Path
root=Path(__file__).resolve().parents[1]
cross=os.environ.get('CROSS',str(Path.home()/'gccsdk/cross/bin/arm-unknown-riscos-'))
rom=Path(sys.argv[1]).resolve(strict=True)
with tempfile.TemporaryDirectory() as tmp,socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock:
    d=Path(tmp)
    (d/'HostFS/Trial').mkdir(parents=True)
    (d/'HostFS/Trial/ReadMe').write_text("ShareFS loopback test\n")
    (d/'Modules').mkdir()
    (d/'build').mkdir()
    def run(*args):
        subprocess.run(args,cwd=d,check=True)
    run(cross+'as','-o','test.o',root/'tests/shareguest.s')
    run(cross+'ld','-e','0','--section-start','.text=0','-o','test.elf','test.o')
    run(cross+'objcopy','-O','binary','-j','.text','test.elf','Modules/Trial')
    (d/'Modules/Order').write_text('Trial\n')
    sock.bind(('127.0.0.1',49281))
    sock.settimeout(.1)
    with (d/'log').open('wb') as log:
        proc=subprocess.Popen([root/'build/shareprobe',rom,'1050','-','2','32','netcli','2'],
                              env=dict(os.environ,DUMP_FRAME='1'),cwd=d,stdout=log,stderr=log)
        found=False
        deadline=time.monotonic()+180
        try:
            while proc.poll() is None and time.monotonic()<deadline:
                try:
                    data,sender=sock.recvfrom(65535)
                except socket.timeout:
                    continue
                if data==b'SFS1'+bytes(8):
                    sock.sendto(data,sender)
                elif data.startswith(b'SFS1'):
                    print('Access packet',len(data),data[:70])
                    if b'testdisc' in data.lower():found=True
        finally:
            if proc.poll() is None:proc.kill()
            proc.wait()
    print((d/'log').read_text()[-440:])
    shutil.copyfile(d/'build/last.ppm',root/'build/shareguest.ppm')
    assert not proc.returncode and found
