"""Boot a generated two-instruction ROM. No commercial ROM or real disc needed."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess,struct,hashlib
exe=Path('build/probe').resolve()
def run(*args,good=True):
    r=subprocess.run([exe,*args],capture_output=True,timeout=20,text=True)
    assert (r.returncode==0)==good,(args,r.returncode,r.stdout,r.stderr)
    return r.stdout
with TemporaryDirectory() as t:
    t=Path(t)
    rom=t/'ROM'
    rom.write_bytes(b'not a valid ROM')
    assert 'ROM must be' in run(rom,'1',good=False)
    rom.write_bytes(struct.pack('<II',0xe2800001,0xeafffffd).ljust(2**21,b'\0'))
    loops=run(rom,'1','-','2','32','loops')
    assert 'PASS 3648 graphics, short transfers and branch chains' in loops
    assert 'PASS 1024 palette merges and 72 indexed loads' in loops
    assert 'PASS 64 copy loops vs interpreter' in loops and 'PASS 24 legacy loads' in loops
    assert 'PASS 128 fills, 16 high addresses, 24 rejected fills, 2 timer waits' in loops
    assert 'PASS low and high data map comparisons' in loops
    assert 'PASS 28288 shifted operands and 8 rejected formats' in loops
    assert 'PASS 76800 resident reference cases' in loops
    assert 'PASS 1024 LDM/STM comparisons' in loops
    assert 'PASS 48 store loops vs interpreter and 12 fallback cases' in loops
    assert 'PASS 26-bit ARM loops vs interpreter' in loops
    assert 'PASS split loop' in loops and 'PASS stable spin' in loops
    assert 'PASS decoded loads and bounds 80640 cases' in loops and 'PASS dispatch boundaries' in loops
    print('PASS decoded blocks, data reads, code changes and dispatch boundaries')
    idle=t/'IdleROM'
    idle.write_bytes(struct.pack('<IIII',0xef042fc5,0xef042fc6,0xe2800001,0xeafffffd).ljust(2**21,b'\0'))
    assert 'PASS Portable_Idle' in run(idle,'1','-','2','32','idlecheck')
    print('PASS Portable_Idle entry, time, IRQ wake, cancel')
    subprocess.run([exe.with_name('idewrite'),rom],cwd=t,timeout=20,check=True)
    for model in ('0','1','2'):
        subprocess.run([exe.with_name('reglist'),rom,model],cwd=t,timeout=20,check=True)
    print('PASS multiple transfers, all register masks, user bank, page crossing and writeback')
    subprocess.run([exe.with_name('netcheck'),rom],cwd=t,timeout=20,check=True)
    subprocess.run([exe.with_name('accesscheck'),rom],cwd=t,timeout=20,check=True)
    # Known two-instruction program, a padded CLEAR, then increasing
    # strings of zeroes. Cross the 9, 10 and 11-bit code boundaries.
    def packed(codes,width):
        bits=sum(c<<(i*width) for i,c in enumerate(codes))
        return bits.to_bytes((len(codes)*width+7)//8,'little')
    header=struct.pack('<4s4I',b'SQSH',1<<21,0,0,0)+b'\x1f\x9d\x8c'
    compressed=bytearray(header+packed(rom.read_bytes()[:8],9)+packed([256]*8,9))
    remains=(1<<21)-8
    codes=[]
    width=9
    length=1
    while remains:
        n=min(length,remains)
        codes.append(0 if n==1 else n+255)
        remains-=n
        if len(codes)==8 or not remains:
            compressed.extend(packed(codes,width))
            codes=[]
        if length+256==1<<width:width+=1
        length+=1
    sq=t/'Select'
    sq.write_bytes(compressed)
    result=run(sq,'1')
    assert 'Squash ROM 2097152 bytes' in result and 'r0=0007a120' in result
    for bad in (header+b'\xff\x01',compressed[:-4],compressed+b'\x00\x00',
                b'SQSH'+b'\xff'*32,header[:-1]+b'\x90'+compressed[len(header):]):
        sq.write_bytes(bad)
        run(sq,'1',good=False)
    print('PASS Squash ROM boot, size limits, dictionary reset and malformed streams')
    missing=t/'absent'
    run(rom,'1',missing,good=False)
    assert not missing.exists()
    disc=t/'hd'
    disc.write_bytes(b'123')
    run(rom,'1',disc,good=False)
    disc.write_bytes(bytes(range(256))*32)
    def digest(p):return hashlib.sha256(p.read_bytes()).hexdigest()
    before=digest(disc),digest(rom)
    for cpu in range(3):
        result=run(rom,'1',disc,str(cpu),'16','ide')
        assert 'r0=0007a120' in result and 'IDE OK' in result,result
    assert (digest(disc),digest(rom))==before
    result=run(rom,'1','-','2','256','ramcheck','8')
    assert 'PASS RAM 256 MB' in result,result
    print(result.splitlines()[-1])
    for size in ('16','32','64','128','256'):
        assert 'r0=0007a120' in run(rom,'1','-','2',size)
    for size in ('192','512'):
        run(rom,'1','-','2',size,good=False)
    subprocess.run([exe.with_name('netcheck'),rom,'256'],cwd=t,timeout=20,check=True)
    for vram in ('2','8'):
        assert 'Scanout OK' in run(rom,'1','-','2','32','scanout',vram)
        assert 'VRAM OK '+vram+' MB' in run(rom,'1','-','2','32','banks',vram)
    assert 'VRAM OK 2 MB' in run(rom,'1','-','2','32','banks')
    run(rom,'1','-','2','32','banks','16',good=False)
    print('PASS VRAM default, banks, dirty flags, mirrors and size bounds')
    sectors=bytearray(b''.join(struct.pack('<H',n)*256 for n in range(260)))
    sectors[0xdc0:0xdc3]=bytes((9,4,2))
    for prefix in (b'',b'X'*512):
        data=bytearray(prefix+sectors)
        if not prefix:data[0xfc0:0xfc3]=bytes((9,5,3))
        disc.write_bytes(data)
        result=run(rom,'1',disc,'2','16','geometry')
        assert 'Geometry OK host_read_calls=20' in result and 'reads=262' in result,result
        assert disc.read_bytes()==data
    print('PASS raw and 512-byte-offset CHS and LBA, IDENTIFY, 256-sector carry, bad address rejection')
    run(rom,'1','-','3',good=False)
    run(rom,'1','-','2','17',good=False)
    print('PASS ROM bounds, machine bounds, 3 CPU selections, 500000 adds per CPU, read/EOF/write/format and unchanged input files')
