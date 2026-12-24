"""HostFS regression tests, private temporary share and synthetic modules."""
import struct,subprocess,tempfile
from pathlib import Path
exe=Path('build/hostcheck').resolve()
for name in ('hostfs','hostfsfiler','hostfsprivate'):
    data=Path('build',name+'.ffa').read_bytes()
    assert data and len(data)%4==0
    if name!='hostfs':
        assert b'Filer_OpenDir HostFS::\0' in data and b'Name disc\0' in data
        assert (b'Filer_OpenDir HostFS::Shared.$' in data)==(name=='hostfsfiler')
with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    (root/'ROM').write_bytes(struct.pack('<I',0xeafffffe).ljust(2**21,b'\0'))
    share=root/'HostFS'
    share.mkdir()
    private=root/'Private'
    private.write_bytes(b'secret')
    (share/'Link').symlink_to(private)
    (share/'Hard').hardlink_to(private)
    (share/'Welcome').write_bytes(b'hello')
    (share/'41[Lat1]').write_bytes(''.join(map(chr,range(160,256))).encode('utf-16le'))
    (share/'Data.zip').write_bytes(b'PK\x05\x06'+bytes(18))
    mods=root/'Modules'
    mods.mkdir()
    for name,title in [('Second',b'B'),('First',b'A')]:
        (mods/name).write_bytes(struct.pack('<6I',0,0,0,0,24,0)+title+b'\0\0\0')
    def run(order,msg,*args):
        (mods/'Order').write_text(order,encoding='ascii')
        result=subprocess.run([exe,'ROM',*args],cwd=root,capture_output=True,text=True,timeout=15)
        assert (result.returncode==0)==msg.startswith('PASS') and msg in result.stdout+result.stderr,result
    run('# Test order\r\nFirst\r\nSecond\n','PASS HostFS')
    run('First\nSecond\n','PASS HostFS','256')
    run('', 'PASS HostFS shutdown','shutdown')
    common=root/'Shared'
    (common/'Apps'/'!Tool').mkdir(parents=True)
    (common/'Apps'/'!Tool'/'!Run').write_bytes(b'tool')
    (common/'Welcome').write_bytes(b'shared')
    (common/'Link').symlink_to(private)
    run('', 'PASS Shared','both')
    run('', 'PASS HostFS shutdown','shutdown','256')
    (common/'Bulk').write_bytes(bytes(range(256))*32768)
    run('', 'PASS Shared 8 MB load','both','256')
    run('First\nFirst\n','Duplicate podule')
    run('^.Private\n','Invalid leaf')
    (mods/'Bad').write_bytes(bytes(128))
    run('Bad\n','Missing module title')
    assert private.read_bytes()==b'secret' and (share/'Welcome').read_bytes()==b'hello'
    run('', 'PASS per-machine disc labels','labels')
    print('PASS HostFS Unicode, ZIP, catalogue, podule order, reset, invalid and duplicate modules, share boundary')
