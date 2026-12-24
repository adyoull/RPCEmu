"""Run after python3 release.py. Verify CRC, SHA256, filetypes and payloads."""
import hashlib
import re
from pathlib import Path
import struct
import zipfile

src=Path(__file__).resolve().parents[1]
output=src.parent
built=src/'build'
expected={'NativeRPC.zip','CoreTest.zip','NativeRPC-source.zip','ShareRelay.zip'}
optional='MWC-Lab.zip'
if (output/optional).is_file():expected.add(optional)
sums={}
for line in (output/'SHA256.txt').read_text('ascii').splitlines():
    checksum,name=line.split('  ')
    assert name not in sums and name in expected
    sums[name]=checksum
assert set(sums)==expected
for name,checksum in sums.items():
    path=output/name
    assert hashlib.sha256(path.read_bytes()).hexdigest()==checksum,name
    with zipfile.ZipFile(path) as z:
        assert z.testzip() is None
        names=z.namelist()
        if name=='NativeRPC-source.zip':
            assert src.name+'/src/neon.s' in names, 'Missing Pi 4 NEON source'
        assert len(names)==len(set(n.lower() for n in names))
        for entry in z.infolist():
            parts=entry.filename.split('/')
            assert all(p not in ('','.','..','build','__pycache__') and '\\' not in p and ':' not in p for p in parts)
            if name=='NativeRPC-source.zip':
                assert parts[0]==src.name and len(parts)>=2
                assert parts[-1].lower() not in {'choices','rom','testdisc','benchdata'}
                assert Path(parts[-1]).suffix.lower() in ('','.py','.md','.txt','.sh','.mk','.cmd','.s','.c','.h')
                assert z.read(entry)==src.joinpath(*parts[1:]).read_bytes(),parts
                continue
            if name=='ShareRelay.zip':
                assert len(parts)==1 and z.read(entry)==(src/entry.filename).read_bytes()
                continue
            assert entry.create_system==13
            tag,length,sign,load,stamp,attrs,unused=struct.unpack('<HH4sIIII',entry.extra)
            assert (tag,length,sign,load>>20,unused)==(0x4341,20,b'ARC0',0xfff,0)
            kind=load>>8&0xfff
            spec={'!Run':0xfeb,'!Boot':0xfeb,'Bench':0xfeb,'RunNEON':0xfeb,'BenchBoth':0xfeb,'BenchCPU':0xfeb,'CPUJIT':0xfeb,'BenchJIT':0xfeb,'BenchBands':0xfeb,'Check':0xfeb,
                  'Order':0xfff,'Welcome':0xfff,'HostTest':0xfeb,'!Sprites':0xff9,'RunImage':0xff8,'!RunImage':0xff8,'Probe':0xff8,'CoreManager':0xffa,'MWCProbe':0xff8,
                  'ShareFS':0xfff,'NetLicence':0xfff,'MbedTLS':0xfff,'Zlib':0xfff,'!Help':0xfff,'Copying':0xfff,'ReadMe':0xfff,'UnixLib':0xfff,'GCCGPL3':0xfff,'GCCExcept':0xfff}
            assert spec[parts[-1]]==kind,parts
            if kind==0xff8:
                data=z.read(entry)
                assert struct.unpack_from('<I',data,16)[0]==0xef000011 and struct.unpack_from('<I',data,40)[0]==0x8000
        if name=='NativeRPC.zip':
            assert all(p.startswith('!RPCEmu/') for p in names)
            assert z.read('!RPCEmu/ShareFS')==(src/'ShareFS.txt').read_bytes()
            licences = {'ReadMe':'Licences.txt', 'GCCGPL3':'GCC-GPL3.txt',
                        'GCCExcept':'GCC-exception.txt', 'UnixLib':'UnixLib.txt',
                        'Copying':'COPYING', 'NetLicence':'NetLicence.txt','MbedTLS':'MbedTLS.txt','Zlib':'Zlib.txt'}
            for leaf, path in licences.items():
                assert z.read('!RPCEmu/Licences/'+leaf)==(src/path).read_bytes(),leaf
            assert '!RPCEmu/HostFS/Welcome' in names and not any(p.startswith('!RPCEmu/Share/') for p in names)
            assert not any(p.endswith(('/CMOS','/MachLock','/LastVM','/AllowWrite')) for p in names)
            app=z.read('!RPCEmu/!RunImage')
            assert app==(built/'pi4/!RunImage,ff8').read_bytes()
            assert '!RPCEmu/NeonImage' not in names
            assert b'NEON graphics' in app
            assert z.read('!RPCEmu/!Run').splitlines()[-1] == b'Run <Obey$Dir>.!RunImage %*0'
            assert '!RPCEmu/RunImage' not in names
            version=(src/'VERSION').read_bytes().strip()
            assert re.fullmatch(rb'[0-9]+(?:\.[0-9]+){3}',version)
            date=rb' \((?:[1-9]|[12][0-9]|3[01]) (?:Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec) [0-9]{4}\)\0'
            assert re.search(re.escape(version)+date,app), 'Check the Info version and release date'
            assert b'RPCEmu '+version+b' ' in app
            assert not any(p.startswith('!RPCEmu/Bench') for p in names)
            assert not {'!RPCEmu/'+x for x in ('Probe','CPUJIT','HostTest','RunNEON','BothData')} & set(names)
            for leaf in ('!Boot','!Run'):
                script=z.read('!RPCEmu/'+leaf).lower()
                assert b'rmload' not in script and b'coremanager' not in script
        elif name=='CoreTest.zip':
            assert b'rmload' not in z.read('!CoreTest/!Run').lower()
            assert z.read('!CoreTest/CoreManager')==(built/'CoreManager,ffa').read_bytes()
        elif name=='ShareRelay.zip':
            assert set(names)=={'ShareRelay.py','ShareRelay.cmd','ShareFS.txt','COPYING'}
        elif name==optional:
            assert 'MWCLab/Check' in names and 'MWCLab/!CoreTest/RunImage' in names
        else:
            for file in ('ShareRelay.cmd','ShareRelay.py','ShareFS.txt','src/access.c','src/access.h','tests/accesscheck.c','tests/relay.py','tests/sharepair.py','tests/shareguest.s','Makefile','COPYING','NetLicence.txt','guest/etherrpcem.s','guest/autosense.s','guest/version.py','guest/EtherVersion.txt','src/net.c','tests/netcheck.c','src/mem.c','src/mem.h','tests/netguest.s','tests/netguest.py','tests/iconv.s','tests/iconv.py','src/slirp/slirp.c','src/guest_subnet.c','release.py','src/wimp.c','src/hostfs.c','src/share.c','src/podulerom.c','guest/hostfs.s','guest/hostfsfiler.s','guest/embed.py','core/worker.c','tests/compare.py'):
                assert src.name+'/'+file in names
    print('PASS',name,len(names),'members')
