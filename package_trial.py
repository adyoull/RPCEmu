"""Build the experimental test application with RISC OS ZIP metadata."""
from package import app,root,build,pack
members=app('!RPCTrial','MRun',88)+[
    ('RunImage',0xff8,(build/'pi4'/'CoreBench,ff8').read_bytes()),
    ('!Help',0xfff,(root/'core'/'MWC.txt').read_bytes()),
    ('Single',0xfeb,'Obey <Obey$Dir>.!Run single\n'),
    ('Control',0xfeb,'Obey <Obey$Dir>.!Run main <Obey$Dir>.ROM402\n'),
    ('PollFast',0xfeb,'Obey <Obey$Dir>.!Run poll <Obey$Dir>.ROM402\n'),
    ('Worker',0xfeb,'Obey <Obey$Dir>.!Run aux <Obey$Dir>.ROM402\n')]
for name,path in [('ReadMe','Licences.txt'),('GCCGPL3','GCC-GPL3.txt'),('GCCExcept','GCC-exception.txt'),
                  ('UnixLib','UnixLib.txt'),('Copying','COPYING'),('NetLicence','NetLicence.txt')]:
    members.append(('Licences/'+name,0xfff,(root/path).read_bytes()))
pack('RPCTrial.zip','!RPCTrial',members)
