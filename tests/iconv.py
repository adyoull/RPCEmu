"""Run a disposable guest test with your Risc PC ROM and NetSurf ZIP."""
from pathlib import Path
import os, subprocess, sys, tempfile, shutil, zipfile

root=Path(__file__).resolve().parents[1]
cross=os.environ.get('CROSS',str(Path.home()/'gccsdk/cross/bin/arm-unknown-riscos-'))
rom=Path(sys.argv[1]).resolve(strict=True)
archive=Path(sys.argv[2]).resolve(strict=True)
probe=Path(sys.argv[3]).resolve(strict=True) if len(sys.argv)>3 else root/'build/probe'
target=root/'build'/'iconv.ppm'
with tempfile.TemporaryDirectory() as name:
    d=Path(name)
    for child in ['Modules','HostFS','build']:
        (d/child).mkdir()
    with zipfile.ZipFile(archive) as z:
        (d/'Iconv').write_bytes(z.read('!System/310/Modules/Iconv'))
        for entry in z.namelist():
            if entry.startswith('!Boot/Resources/!Unicode/') and not entry.endswith('/'):
                out=d/'HostFS'/entry[len('!Boot/Resources/'):]
                assert (d/'HostFS') in out.resolve().parents
                out.parent.mkdir(exist_ok=True,parents=True)
                out.write_bytes(z.read(entry))
    def run(*args):
        subprocess.run(args,cwd=d,check=True)
    run(cross+'as','-o','test.o',root/'tests/iconv.s')
    run(cross+'ld','-e','0','--section-start','.text=0','-o','test.elf','test.o')
    run(cross+'objcopy','-O','binary','-j','.text','test.elf','Modules/FSCheck')
    (d/'Modules/Order').write_text('FSCheck\n')
    result=subprocess.run([probe,rom,'800','-','2','32','netcli','2'],
                          env=dict(os.environ,DUMP_FRAME='1'),cwd=d,check=True,
                          capture_output=True,timeout=180,text=True)
    print(result.stdout[-370:])
    shutil.copyfile(d/'build/last.ppm',target)
    print('Inspect',target,'for the Iconv PASS line')
