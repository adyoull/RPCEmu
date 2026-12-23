"""Build RISC OS ZIP with SparkFS/Info-ZIP Acorn extra fields. No user media."""
from pathlib import Path
import zipfile,struct
root=Path(__file__).resolve().parent
build=root/"build"
def sprite(name,core=False):
    # A hand-drawn pixel icon, RGBX at 90dpi, 1-bit mask, one sprite per file.
    length=34
    colours={"k":0x2a211c,"p":0x654c38,"w":0xfaf6ec,"s":0xc6b099,
             "g":0x91d04c,"b":0xd59835,"c":0xf2e98c,"o":0x4077fb}
    rows=[[" "]*length for _ in range(length)]
    def rect(x,y,w,h,c):
        for row in rows[y:y+h]:row[x:x+w]=[c]*w
    rect(2,4,30,23,"k");rect(3,5,28,21,"s");rect(4,6,26,18,"w")
    rect(5,7,24,16,"p");rect(6,8,22,14,"b")
    if core:
        for x in (9,18):
            for y in (8,15):
                rect(x,y,7,7,"k");rect(x+1,y+1,5,5,"g" if x==18 and y==8 else "w")
    else:
        rect(9,10,16,10,"k");rect(10,11,14,8,"w");rect(10,13,14,6,"c")
        rect(12,15,5,2,"g");rect(27,24,2,1,"g")
    rect(1,27,32,6,"k");rect(2,28,30,4,"s");rect(3,28,27,1,"w")
    rect(19,30,10,1,"p");rect(4,30,2,1,"o")
    pixels=b''.join(struct.pack("<I",colours.get(c,0)) for row in rows for c in row)
    mask=b''.join(struct.pack("<Q",sum((c!=" ")<<i for i,c in enumerate(row))) for row in rows)
    n=44+len(pixels)+len(mask)
    return struct.pack("<4I12s7I",1,16,16+n,n,name.lower().encode(),33,33,0,31,44,
                       44+len(pixels),6<<27|90<<14|90<<1|1)+pixels+mask

def pack(filename,name,members):
    archive=build/filename
    with zipfile.ZipFile(archive,'w') as z:
        for path,kind,data in members:
            if isinstance(data,str):data=data.encode("latin1")
            entry=zipfile.ZipInfo(name+"/"+path,(2026,12,22,0,0,0))
            stamp=400688640000 # fixed epoch in centiseconds since 1900
            entry.extra=struct.pack("<HH4sIIII",0x4341,20,b"ARC0",0xfff00000|(kind<<8)|
                                     (stamp>>32),stamp&0xffffffff,0x23,0)
            entry.create_system=13
            z.writestr(entry,data,compress_type=zipfile.ZIP_DEFLATED)
    with zipfile.ZipFile(archive) as z:
        assert z.testzip() is None
        for i in z.infolist():
            assert i.extra[4:8]==b'ARC0'
            assert 'rom' not in Path(i.filename).name.lower()
    print(archive)

def app(name,var,slot):
    return [('!Boot',0xfeb,f'Set {var}$Dir <Obey$Dir>\nIconSprites <Obey$Dir>.!Sprites\n'),
            ('!Run',0xfeb,f'Obey <Obey$Dir>.!Boot\nWimpSlot -min {slot}M -max {slot}M\nRun <Obey$Dir>.RunImage %*0\n'),
            ('!Sprites',0xff9,sprite(name,name=="!CoreTest"))]

if __name__=="__main__":
    pack('NativeRPC.zip','!RPCEmu',app('!RPCEmu','NRPX',88)+[
        ('Shared/Welcome',0xfff,'Shared is common to all machines in this copy of !RPCEmu.\n'),
        ('HostFS/Welcome',0xfff,'HostFS works. This text came from !RPCEmu.HostFS on the host\n'),
        ('Modules/Order',0xfff,'# One guest module filename per line. See !Help.\n'),
        ('HostTest',0xfeb,'Obey <Obey$Dir>.!Run -hosttest\n'),
        ('Bench',0xfeb,'Obey <Obey$Dir>.!Run -bench\n'),
        ('BenchBoth',0xfeb,'Obey <Obey$Dir>.!Run -benchboth\n'),
        ('BenchCPU',0xfeb,'Obey <Obey$Dir>.!Run -benchcpu\n'),
        ('CPUJIT',0xfeb,'Obey <Obey$Dir>.!Run -cpujit\n'),
        ('BenchJIT',0xfeb,'Obey <Obey$Dir>.!Run -benchjit\n'),
        ('BenchBands',0xfeb,'Obey <Obey$Dir>.!Run -benchbands\n'),
        ('RunNEON',0xfeb,'Obey <Obey$Dir>.!Run -neon %*0\n'),
        ('RunImage',0xff8,(build/'pi4'/'RunImage,ff8').read_bytes()),
        ('Probe',0xff8,(build/'pi4'/'Probe,ff8').read_bytes()),
        ('ShareFS',0xfff,(root/'ShareFS.txt').read_bytes()),
        ('!Help',0xfff,(root/'Help.txt').read_bytes()),
        ('Licences/ReadMe',0xfff,(root/'Licences.txt').read_bytes()),
        ('Licences/GCCGPL3',0xfff,(root/'GCC-GPL3.txt').read_bytes()),
        ('Licences/GCCExcept',0xfff,(root/'GCC-exception.txt').read_bytes()),
        ('Licences/UnixLib',0xfff,(root/'UnixLib.txt').read_bytes()),
        ('Licences/Copying',0xfff,(root/'COPYING').read_bytes()),
        ('Licences/NetLicence',0xfff,(root/'NetLicence.txt').read_bytes())])
    if (build/'CoreTest,ff8').is_file():
        pack('CoreTest.zip','!CoreTest',app('!CoreTest','NCore',4)+[
             ('RunImage',0xff8,(build/'CoreTest,ff8').read_bytes()),
             ('CoreManager',0xffa,(build/'CoreManager,ffa').read_bytes()),
             ('UnixLib',0xfff,(root/'UnixLib.txt').read_bytes()),
             ('Copying',0xfff,(root/'COPYING').read_bytes()),
             ('!Help',0xfff,(root/'CoreTest.txt').read_bytes())])
