"""Convert only the pinned toolchain's static ARM lab images.

Modern binutils emits a System V EI_OSABI for ARM EABI. Classic elf2aif
requires the older ARM identifier. Check the executable layout separately,
normalise this one byte in a scratch copy, then verify the loaded payload.
No relocation, instruction or float ABI translation is done here.
"""
import os, struct, subprocess, tempfile
from pathlib import Path

def require(value,reason):
    if not value:raise ValueError(reason)

def convert(source,target):
    data=bytearray(source.read_bytes())
    require(data[:7]==b'\x7fELF\x01\x01\x01' and data[7] in (0,97),'expected ELF32 LE')
    kind,isa,version,entry,ph,_,flags,size,stride,count=struct.unpack_from('<HHIIIIIHHH',data,16)
    require((kind,isa,version,size,stride)==(2,40,1,72,32),'expected ARM executable with RISC OS extended header')
    require((flags>>24)==5 and ph==72 and entry%4==0,'expected ARM EABI5 ARM-state entry')
    segments=[]
    for i in range(count):
        tag,offset,address,physical,length,total,access,align=struct.unpack_from('<8I',data,ph+i*stride)
        require(tag in (1,0x70000001),'unexpected or dynamic program header')
        if tag==1:
            require(address==physical==0x8000+offset and length<=total and offset+length<=len(data),'unexpected segment layout')
            segments.append((offset,length,total,access))
    require(len(segments)==2,'expected code and data')
    (start,ro,mem,rx),(rw,lenrw,memrw,attr)=segments
    require(start==0 and ro==mem==rw and (rx,attr)==(5,6),'expected contiguous RX/RW segments')
    require(0x8080<=entry<0x8000+ro and 0x8000+rw+memrw<0x800000,'entry or memory outside lab bounds')
    data[7]=97
    with tempfile.TemporaryDirectory() as d:
        tmp=Path(d)/'lab.elf'
        tmp.write_bytes(data)
        output=Path(d)/'lab.aif'
        subprocess.run([os.environ.get('ELF2AIF','elf2aif'),str(tmp),str(output)],check=True)
        binary=output.read_bytes()
        require(binary[128:ro+lenrw]==data[128:ro+lenrw],'loaded payload changed')
        branch=struct.unpack_from('<I',binary,12)[0]
        require(branch>>24==0xeb and 0x8014+4*(branch&0xffffff)==entry,'bad AIF entry')
        target.write_bytes(binary)

if __name__=='__main__':
    for name in ['MWCWimp','MWCProbe']:
        convert(Path('build',name+',e1f'),Path('build',name+',ff8'))
