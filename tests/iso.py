"""Create an isolated ISO 9660 test disc. No guest firmware included."""
import struct
from pathlib import Path
import sys

def both(n, fmt):
    return struct.pack('<'+fmt,n)+struct.pack('>'+fmt,n)

def entry(block,length,is_dir,name):
    size = 33+len(name)+(len(name)%2==0)
    return (bytes([size,0])+both(block,'I')+both(length,'I')+bytes([126,1,1,0,0,0,0,is_dir*2,0,0])
            +both(1,'H')+bytes([len(name)])+name).ljust(size,b'\0')

def image(path, name, data):
    size = 32
    cd=bytearray(2048*size)
    p=memoryview(cd)[16*2048:17*2048]
    p[:7]=b'\1CD001\1'
    p[8:40]=b'RPCEMU'.ljust(32)
    p[40:72]=name.ljust(32)
    p[80:88]=both(size,'I')
    p[120:132]=both(1,'H')*2+both(2048,'H')
    p[132:140]=both(10,'I')
    p[140:144]=struct.pack('<I',18)
    p[148:152]=struct.pack('>I',19)
    root=entry(20,2048,True,b'\0')
    p[156:190]=root
    p[190:813]=b' '*623
    p[881]=1
    cd[17*2048:17*2048+7]=b'\xffCD001\1'
    for i,endian in enumerate(('<','>')):
        off=(18+i)*2048
        cd[off:off+10]=struct.pack(endian+'BBIHBB',1,0,20,1,0,0)
    directory=root+entry(20,2048,True,b'\1')+entry(21,len(data),False,b'TEST.TXT;1')
    cd[20*2048:20*2048+len(directory)]=directory
    cd[21*2048:21*2048+len(data)]=data
    path.write_bytes(cd)

if __name__=='__main__':
    import tempfile, subprocess
    with tempfile.TemporaryDirectory() as tmp:
        root=Path(tmp)
        image(root/'one.iso', b'FIRST', b'RPCEmu first CD\r\n')
        image(root/'two.iso', b'SECOND', b'RPCEmu second CD\r\n')
        (root/'bad.iso').write_bytes(bytes(32*2048))
        subprocess.run([Path(sys.argv[1]).resolve()],cwd=root,check=True)
        assert (root/'one.iso').read_bytes()[21*2048:21*2048+6]==b'RPCEmu'
