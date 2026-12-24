"""Recreate the public archives. Use an explicit allowlist for source files."""
import hashlib,shutil,zipfile,runpy
from pathlib import Path
root=Path(__file__).resolve().parent
runpy.run_path(str(root/'package.py'),run_name='__main__')
output=root.parent
names=['NativeRPC.zip','CoreTest.zip']
for name in names:
    shutil.copyfile(root/'build'/name,output/name)
relay=['ShareRelay.py','ShareRelay.cmd','ShareFS.txt','COPYING']
names.append('NativeRPC-source.zip')
with zipfile.ZipFile(output/names[-1],'w',compression=zipfile.ZIP_DEFLATED) as z:
    paths=[root/p for p in ('VERSION','Makefile','PI4.md','BENCHMARKS.md','units.mk',*relay,'UnixLib.txt','NativeBench.txt','package.py','release.py',
                            'package_trial.py','prepare_tls.py','MbedTLS.txt','Zlib.txt','Help.txt','NetLicence.txt','Licences.txt','GCC-GPL3.txt','GCC-exception.txt','MWCLab.txt','package_mwc.py','CoreTest.txt','README.md','CORE.md','DEVELOPMENT.md')]
    for sub,exts in [('guest',{'.s','.py','.txt','.md'}),('src/slirp',{'.c','.h'}),('src',{'.c','.h','.s'}),('core',{'.txt','.c','.s','.h','.sh','.py'}),('tests',{'.py','.c','.s','.txt','.mk'}),('bench',{'.txt'})]:
        paths+=sorted((p for p in (root/sub).iterdir() if p.suffix in exts),key=lambda p:p.name)
    for p in paths:
        arc=zipfile.ZipInfo(root.name+'/'+p.relative_to(root).as_posix(),(2026,12,22,0,0,0))
        arc.create_system=3
        z.writestr(arc,p.read_bytes(),compress_type=zipfile.ZIP_DEFLATED)
names.append('ShareRelay.zip')
with zipfile.ZipFile(output/names[-1],'w') as z:
    for name in relay:
        arc=zipfile.ZipInfo(name,(2026,12,22,0,0,0))
        arc.create_system=3
        z.writestr(arc,(root/name).read_bytes(),compress_type=zipfile.ZIP_DEFLATED)
if (output/'MWC-Lab.zip').is_file():
    names.append('MWC-Lab.zip')
with (output/'SHA256.txt').open('w',encoding='ascii',newline='\n') as sums:
    for name in names:
        with zipfile.ZipFile(output/name) as z:assert z.testzip() is None
        sums.write(hashlib.sha256((output/name).read_bytes()).hexdigest()+'  '+name+'\n')
