"""Optional lab only. Build its two programs first with core/build-mwc.sh."""
from pathlib import Path
import hashlib, os, shutil
from package import app, build, pack, root
lib=Path(os.environ['MWC_LIB'])
if hashlib.sha256((lib/'libunixlib.a').read_bytes()).hexdigest()!='4f15b1719e44da7a1d32927345abf85c8a280e16c73d05dd73546a5f747ce2e1':
    raise SystemExit('Unexpected experimental runtime')
license=(lib/'LICENCE').read_bytes()
if b'UnixLib Copyright' not in license or len(license)<2000:raise SystemExit('Missing UnixLib notices')
info=(root/'MWCLab.txt').read_bytes()
members=[('ReadMe',0xfff,info),('MWCProbe',0xff8,(build/'MWCProbe,ff8').read_bytes()),
         ('Copying',0xfff,(root/'COPYING').read_bytes()),('UnixLib',0xfff,license)]
requirements=('RMEnsure SharedUnixLibrary 1.16 RMLoad System:Modules.SharedULib\n'
              'RMEnsure ARMEABISupport 1.04 RMLoad System:Modules.ARMEABISupport\n')
for name,kind,data in app('!CoreTest','MWCLab',8):
    if name=='!Run':data=requirements+data
    members.append(('!CoreTest/'+name,kind,data))
members.append(('Check',0xfeb,'Obey <Obey$Dir>.!CoreTest.!Run -check\n'))
members+=[('!CoreTest/RunImage',0xff8,(build/'MWCWimp,ff8').read_bytes()),('!CoreTest/!Help',0xfff,info)]
pack('MWC-Lab.zip','MWCLab',members)
shutil.copyfile(build/'MWC-Lab.zip',root.parent/'MWC-Lab.zip')

sums=root.parent/'SHA256.txt'
if sums.is_file():
    lines=[line for line in sums.read_text('ascii').splitlines() if not line.endswith('  MWC-Lab.zip')]
    lines.append(hashlib.sha256((root.parent/'MWC-Lab.zip').read_bytes()).hexdigest()+'  MWC-Lab.zip')
    sums.write_text('\n'.join(lines)+'\n',encoding='ascii',newline='\n')
