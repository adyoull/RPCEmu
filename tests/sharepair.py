"""Two disposable 5.30 guests. One exports a file and the other reads it.
The wire exists solely on loopback and the peer alias is the guest gateway.
The test never uses the LAN, installs boot resources or needs a default route.
"""
from pathlib import Path
import os, socket, time, subprocess, tempfile, shutil, sys
root=Path(__file__).resolve().parents[1]
sys.dont_write_bytecode=True
sys.path.insert(0,str(root))
from ShareRelay import Relay, PORTS, LINK
import ipaddress as ip

# Only replace the physical LAN and its socket endpoints. Both guests
# pass through the production helper on transmit and on receive.
class Tap:
    def __init__(self,side,port):
        self.side,self.port=side,port
    def sendto(self,data,dest):
        relays[1-self.side].from_lan(data,("100.64.0.1",self.port),dest[1])
    def send(self,data):
        global seen
        sock.sendto(data,("127.0.0.1",49282 if self.side else 49280))
        if self.side and data[10:12]==(49171).to_bytes(2,"big") and content in data[12:]:
            seen=True

relays=[Relay(ip.IPv4Interface("100.64.0.3/10"),ip.IPv4Address("100.64.0.1")) for _ in range(2)]
for i,relay in enumerate(relays):
    relay.sockets={p:Tap(i,p) for p in (*PORTS, LINK)}
cross=os.environ.get('CROSS',str(Path.home()/'gccsdk/cross/bin/arm-unknown-riscos-'))
rom=Path(sys.argv[1]).resolve(strict=True)
content=b"Read through ShareFS from a second RISC OS guest"
with tempfile.TemporaryDirectory() as tmp,socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock:
    sock.bind(('127.0.0.1',49281))
    sock.settimeout(.05)
    procs=[]
    logs=[]
    seen=False
    counts={}
    try:
        for i in range(2):
            d=Path(tmp)/str(i)
            (d/'HostFS').mkdir(parents=True)
            (d/'Modules').mkdir()
            (d/'build').mkdir()
            if i==0:
                (d/'HostFS/Trial').mkdir()
                (d/'HostFS/Trial/ReadMe').write_bytes(content+b'\n')
            def run(*args):
                subprocess.run(args,cwd=d,check=True)
            extra=['--defsym','CLIENT=1'] if i else []
            run(cross+'as',*extra,'-o','test.o',root/'tests/shareguest.s')
            run(cross+'ld','-e','0','--section-start','.text=0','-o','test.elf','test.o')
            run(cross+'objcopy','-O','binary','-j','.text','test.elf','Modules/Trial')
            (d/'Modules/Order').write_text('Trial\n')
            env=dict(os.environ,DUMP_FRAME='1',TEST_PAIR='1')
            env.pop('TEST_CLIENT',None)
            if i:env['TEST_CLIENT']='1'
            logs.append((d/'log').open('wb'))
            procs.append(subprocess.Popen([root/'build/shareprobe',rom,'1550' if not i else '1250','-','2','32','netcli','2'],
                  env=env,cwd=d,stdout=logs[i],stderr=logs[i]))
        deadline=time.monotonic()+240
        while any(p.poll() is None for p in procs) and time.monotonic()<deadline:
            try:
                data,sender=sock.recvfrom(65535)
            except socket.timeout:
                continue
            if data.startswith(b'SFS1') and sender[1] in (49280,49282):
                i=int(sender[1]==49282)
                key=(i,int.from_bytes(data[10:12],'big'))
                counts[key]=counts.get(key,0)+1
                relays[i].from_pi(data)
    finally:
        for i,p in enumerate(procs):
            if p.poll() is None:p.kill()
            p.wait()
            logs[i].close()
            d=Path(tmp)/str(i)
            print('guest',i,(d/'log').read_text()[-345:])
            if (d/'build/last.ppm').exists():
                shutil.copyfile(d/'build/last.ppm',root/'build'/('client.ppm' if i else 'server.ppm'))
    print(counts)
    assert all(p.returncode==0 for p in procs) and seen
    print('PASS file payload from the other guest over ShareFS UDP 49171')
